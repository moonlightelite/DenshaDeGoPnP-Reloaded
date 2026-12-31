"""Area model packs of the PC release (the sources of the scenery archives ``<Line>Model.aar``, module C).

``cddata/mapdata/<line>_D/areapacNN.dat``: root DAT [0] map geometry, [1] DAT of the area's PDB model
records (the ARM build's oki catalog: record index = the catalog slot of the original's
``OkiPtrTable``), [2], [3] other data.  ``localmod_<LINE>_D_NN.h`` names the records
(``#define PDB_<NAME> <index>``); ``sectxmNN.dat`` holds the area's textures (the PDB texture bindings
index it).  The ARM archive's entry id of a record is ``0x44000000 | token`` where ``token`` is the entry
of the original ELF's oki token table (``src/assets/oki_line_tokens.h``: tokens[area][slot]).

Archive <-> pack directories (the ARM has no night variant of the packs: the N directories carry the same
models, only the textures differ)::

    ChuoModel.aar       chuoA_D   (76 areas)         OsakaModel.aar    osakaA_D (23) + osakaB_D (19)
    YamanoteAModel.aar  yamanoteA_D (28)             YamanoteBModel.aar yamanoteB_D (41)
    TokaidoModel.aar    tokaido_D (91)
"""

import os
import re
import struct

try:
    from . import models_ps2 as P
except ImportError:
    import models_ps2 as P

ARCHIVE_PACKS = {
    'ChuoModel': [('chuoA_D', 'kOkiChuo')],
    'YamanoteAModel': [('yamanoteA_D', 'kOkiYamanoteA')],
    'YamanoteBModel': [('yamanoteB_D', 'kOkiYamanoteB')],
    'OsakaModel': [('osakaA_D', 'kOkiOsakaA'), ('osakaB_D', 'kOkiOsakaB')],
    'TokaidoModel': [('tokaido_D', 'kOkiTokaido')],
}


def repo_root():
    here = os.path.dirname(os.path.abspath(__file__))
    return os.path.normpath(os.path.join(here, '..', '..', '..'))


_TOKENS = {}


def oki_tokens(table, header=None):
    """({area sizes}, tokens) of one table of oki_line_tokens.h, e.g. 'kOkiYamanoteA' -> (sizes, [area][slot] tokens)"""
    if not _TOKENS:
        header = header or os.path.join(repo_root(), 'src', 'assets', 'oki_line_tokens.h')
        with open(header) as f:
            txt = f.read()
        for m in re.finditer(r'inline constexpr int (kOki\w+)AreaSizes\[(\d+)\] = \{([^}]*)\};\s*'
                             r'inline constexpr std::uint32_t kOki\w+Tokens\[(\d+)\] = \{([^}]*)\};', txt, re.S):
            sizes = [int(x) for x in m.group(3).split(',')]
            flat = [int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]+', m.group(5))]
            per = []
            o = 0
            for s in sizes:
                per.append(flat[o:o + s])
                o += s
            _TOKENS[m.group(1)] = per
    return _TOKENS[table]


def area_pack(pc_root, packdir, area):
    """root entries of areapacNN.dat -> list of raw entries"""
    path = os.path.join(pc_root, 'cddata', 'mapdata', packdir, 'areapac%02d.dat' % area)
    with open(path, 'rb') as f:
        return P.dat_split(f.read())


def area_records(pc_root, packdir, area):
    """PDB records (bytes) of an area pack"""
    ents = area_pack(pc_root, packdir, area)
    return P.dat_split(ents[1])


def local_names(pc_root, packdir, area):
    """{index: NAME} of localmod_<LINE>_D_NN.h (upper case defines)"""
    d = os.path.join(pc_root, 'cddata', 'mapdata', packdir)
    suffix = '_%02d.h' % area
    out = {}
    for fn in os.listdir(d):
        if fn.lower().startswith('localmod_') and fn.endswith(suffix):
            with open(os.path.join(d, fn), 'rb') as f:
                for line in f.read().decode('cp932', 'replace').splitlines():
                    m = re.match(r'#define\s+PDB_(\S+)\s+(\d+)', line)
                    if m:
                        out[int(m.group(2))] = m.group(1)
            break
    return out
