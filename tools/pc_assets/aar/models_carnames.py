"""Car part names from the original's own link tables (module C2).

The part records of a car slot are in the order of the car type's link table (`trainmdlattr`, ELF 0x425048; `initTrainMdlTable` 0x1b5a20
records the AUTHORED position of every record, and `__settrainobjlink` 0x1b2478 / `__settrainattr` 0x1b259c select a car's parts by that
position: ordinal = record index in the slot = the part's AAR entry id offset / 2).  The tables are copied verbatim into
``src/assets/train_tables.h`` (kTrainMdl: id, aux, file, bank counts, attr; kTrainLink00..25: {typeTag, flags}).  The tag / flag words say
what every record is (docs: ``assets/train_model.h``, the 2026-08-11c lock):

    tag 1  flags 0x1       b            main object
    tag 10 flags 0x8000    bn           (night / lit body)
    tag 11 flags 0x8       bre          environment highlight
    tag 0  flags 0x2000    bsh          shadow
    tag 4  flags 0x10000   bsp          specular / blend layer
    tag 8  flags 0x804 / 0x1004 / 0x22 / 0x42 / 0x82 / 0x102 / ...   fb0 fb1 ff0 ff1 ff2 ff3 ...   light slots (rear-only dim / front-only bright)
    tag 8  flags 0x10                   L            middle-car marker
    tag 9  flags 0x4 / 0x2              lb / lf
    tag 7  flags 0x4 / 0x2              mb / mf
    tag 14 / 15 / 16                    the sign banks: copies zz00 .. (bank 0 count + bank 1 count + bank 2 count records)

So the record count of a slot, the tags and the bank counts of the trainmdl row that uses it give every name.  `slot_names(archive, aux, n)`
returns the ARM's own spelling (`B BN Bre Bsh Bsp FB0 FB1 FF0 FF1 [FF2 FF3] [L] LB LF MB MF ZZ00 ..`) or None when no row fits the slot's record
count (dead slots, authoring exceptions): `models_cars.infer_part_names` is the fallback.

The header is read from the repository (``src/assets/train_tables.h``, generated from the ELF by tools/extract_train_tables.py); nothing here
is asset data.
"""

import os
import re

_HERE = os.path.dirname(os.path.abspath(__file__))
HEADER = os.path.normpath(os.path.join(_HERE, '..', '..', '..', 'src', 'assets', 'train_tables.h'))

_TABLES = {}


def load_tables(path=None):
    """-> dict(rows=[{id, aux, file, bank0, bank1, bank2, attr}], links=[[(tag, flags)] x 26], archives=[names])"""
    path = path or HEADER
    t = _TABLES.get(path)
    if t is not None:
        return t
    with open(path) as f:
        s = f.read()
    rows = []
    for m in re.finditer(r'\{(\d+), (\d+), (\d+), (\d+), [-\d.e+f]+, [-\d.e+f]+, [-\d.e+f]+, [-\d.e+f]+, (\d+), (\d+), (\d+)\},\s*//', s):
        rid, aux, fil, b0, b1, b2, attr = (int(x) for x in m.groups())
        rows.append(dict(id=rid, aux=aux, file=fil, bank0=b0, bank1=b1, bank2=b2, attr=attr))
    links = []
    for k in range(26):
        m = re.search(r'kTrainLink%02d\[\d+\] = \{[^\n]*\n\s*(.*?)\n\};' % k, s, re.S)
        links.append([(int(a), int(b, 16)) for a, b in re.findall(r'\{(\d+), 0x([0-9a-f]+)u\}', m.group(1))])
    archives = re.findall(r'"\.\./Data/([^"]+)\.aar"', s)
    t = dict(rows=rows, links=links, archives=archives)
    _TABLES[path] = t
    return t


_LIGHT = {0x804: 'FB0', 0x1004: 'FB1', 0x22: 'FF0', 0x42: 'FF1', 0x82: 'FF2', 0x102: 'FF3', 0x202: 'FF4', 0x402: 'FF5'}


def record_name(tag, flags):
    """the ARM's spelling of one link record (the sign banks are named by `slot_names`)"""
    if tag == 1:
        return 'B'
    if tag == 10:
        return 'BN'
    if tag == 11:
        return 'Bre'
    if tag == 0:
        return 'Bsh'
    if tag == 4:
        return 'Bsp'
    if tag == 8:
        return _LIGHT.get(flags, 'L') if flags != 0x10 else 'L'
    if tag == 9:
        return 'LB' if flags & 4 else 'LF'
    if tag == 7:
        return 'MB' if flags & 4 else 'MF'
    return None


def slot_names(archive, aux, nrec, tables=None):
    """part names of slot `aux` (the trainmdl rows' aux index) of `archive` for `nrec` records, or None"""
    t = tables or load_tables()
    try:
        file_id = 270 + t['archives'].index(archive)
    except ValueError:
        return None
    for row in t['rows']:
        if row['file'] != file_id or row['aux'] != aux:
            continue
        table = t['links'][row['attr']]
        names = []
        nsign = (row['bank0'] + row['bank1'] + row['bank2']) if any(tag >= 14 for tag, _ in table) else 0     # a table without a sign record links none
        zz = 0
        for tag, flags in table:
            if tag >= 14:
                continue
            names.append(record_name(tag, flags))
        base = len(names)
        if nsign and base < nrec <= base + nsign:        # a slot may hold fewer copies than the row counts (Tok33_2_2 slot 1: one of two)
            nsign = nrec - base
        names += ['ZZ%02d' % i for i in range(nsign)]
        if len(names) == nrec:
            return names
    return None


# Authored spellings the tables cannot give (measured on the ARM archives; the engine matches parts case-insensitively and treats every name that
# starts with z as a sign part, so these only matter for byte-level equality of the entry names).  PROVENANCE: ARM entry names.
def apply_spelling(archive, slot, names):
    names = list(names)
    if archive in ('Chu23_1', 'Chu23_2'):                                  # lights spelled fb00 fb01 ff00 .. ff03
        names = [{'FB0': 'fb00', 'FB1': 'fb01', 'FF0': 'ff00', 'FF1': 'ff01', 'FF2': 'ff02', 'FF3': 'ff03'}.get(n, n) for n in names]
    if archive in ('Tok10_1', 'Yam10_3', 'Yam10_4'):                       # signs Z00 Z01 ..
        names = [('Z' + n[2:]) if n.startswith('ZZ') else n for n in names]
    if archive == 'Chu26_1' and slot in (0, 1):                            # ZZ00 ZZ01 ZZa .. ZZh
        names = [('ZZ' + 'abcdefgh'[int(n[2:]) - 2]) if n.startswith('ZZ') and 2 <= int(n[2:]) <= 9 else n for n in names]
    if archive in ('Chu29_1', 'Chu29_1a', 'Chu29_1b') and slot in (0, 1):  # ZZ00 .. ZZ03 ZZa ZZa2 ZZb ZZb2
        names = [{'ZZ04': 'ZZa', 'ZZ05': 'ZZa2', 'ZZ06': 'ZZb', 'ZZ07': 'ZZb2'}.get(n, n) for n in names]
    if archive == 'Tok07_1' and slot == 0 and len(names) > 13 and names[13] == 'MF':
        names[13] = 'MFlwo'
    # case styles (the engine compares case-insensitively, but its tests and the lane's tools look entries up by the ARM spelling)
    if archive in _BN_ALL or (archive == 'Chu18_1' and 2 <= slot <= 5) or (archive in ('Chu23_1', 'Chu23_2') and slot >= 2):
        names = ['Bn' if n == 'BN' else n for n in names]
    if archive in ('Chu23_1', 'Chu23_2') and slot < 2:
        names = [{'BN': 'Bn', 'LB': 'Lb', 'LF': 'Lf', 'MB': 'Mb', 'MF': 'Mf'}.get(n, n) for n in names]
    if archive in _LOWER:
        names = [n.lower() for n in names]
    if archive in ('Osa21_1', 'Osa21_1a', 'Osa21_1b') and slot == 1:
        names = ['bsp' if n == 'Bsp' else n for n in names]
    return names


_BN_ALL = ('Chu09_1', 'Chu09_1a', 'Chu09_1b', 'Chu09_3', 'Tok09_2', 'Tok45_1', 'Yam05_3', 'Yam39_1')     # `Bn` instead of `BN`
_LOWER = ('Chu10_2', 'Chu13_1', 'Yam10_4', 'Yam15_1', 'Yam15_2')                                          # every part name lower case


def entry_stem(archive, slot, part):
    """the `<archive>S<slot>` stem of an entry name in the ARM's spelling (authoring tool noise, PROVENANCE: ARM entry names): `Yam10_4s00`,
    `chu13_1s02`, `CHU14_1S05` ...; the standard is `<archive>S<slot:02d>`"""
    std = '%sS%02d' % (archive, slot)
    pl = part.lower()
    if archive == 'Yam10_4':
        return '%ss%02d' % (archive, slot)
    if archive == 'Chu13_1':
        if slot == 0 and pl in ('b', 'bre', 'bsp'):
            return '%ss%02d' % (archive, slot)
        return '%ss%02d' % (archive.lower(), slot)
    if archive in ('Yam15_1', 'Yam15_2') and slot == 5 and pl in ('b', 'bre', 'bsp'):
        return '%ss%02d' % (archive, slot)
    if archive == 'Chu14_1' and slot == 5 and pl in ('bn', 'bsh'):
        return '%sS%02d' % (archive.upper(), slot)
    return std
