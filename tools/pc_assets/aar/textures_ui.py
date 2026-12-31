"""The four Plug & Play UI atlases (`DiaThumb.atx`, `OptionMenu.atx`, `TitleMenu.atx`, `Warning.atx`) from the PC data (module P).

The ARM build replaces textures of the PC / PS2 menu packs by children of two of these files: the original's `ReplaceUsMenuTexture`
(0x21401c), `ReplaceFjMenuTexture` (0x2140b4) and `ReplaceLectTexture` (0x214108) walk tables of {pack slot, child resource id}
(`src/graphics/menu_alias_atlas.h`, read from the ELF, Ghidra and Binary Ninja agree).  The PC release ships the same packs, so every
replaced slot is a PC texture of the same role:

* DiaThumb.atx (512 x 160): 33 children 0x510001..0x510021 = the 56 x 40 line / train photographs of the diagram list = slots of
  `cddata/menu/menu_mem_us.dat` (same size, same photographs: measured rms 7 - 21 against the ARM pixels, the PC picture is a 4-bit
  era re-quantisation); the child ids and the slots come from the ELF table, the sheet layout is a plain grid (the ARM's order is the
  authoring tool's);
* OptionMenu.atx: 41 children 0x510100..0x510128: the controller picture (`menu_mem_fj.dat` slot 257), five icons (US slots 476 / 477 /
  495 / 496 / 497), two controller pages (`cddata/2d/lect_mem.dat` slots 2 and 3) and the 32 train / diagram name plates (US slots 291..322): PC
  pictures, the plates carry the PS2 version's names; child 0x510103 has no table entry (marked placeholder); the sheet is packed with `libpack`;
* TitleMenu.atx (1024 x 464): child 0x520000 = the "Push Start Button" band (here: the PC's PUSH START strip of `title_mem.dat`), child
  0x520001 = the 748 x 420 title picture (here: a PC title photograph `cddata/menu/bg/title_BG003.TXM`, 600 x 420 stretched to 16:9, with the
  PC logo): the Plug & Play logo and the E231 photograph have no PC counterpart;
* Warning.atx (4096 x 2016): the legal warning pages: marked placeholders (no PC source), 8 children 0x520100..0x520107 of 1280 x 720.

What is NOT derived (the only metadata the ARM files add; `arm_metadata` can supply it exactly): the child rectangles / centres of the ARM
sheets, the 8 + 2 child counts and id bases of Warning / TitleMenu.  Without it the tables above are generated and the files load in the
original (the first-generation one-child placeholders crashed it).
"""

import os
import re

import numpy as np

try:
    from . import libpack
    from . import textures as tx
    from . import textures_placeholder as ph
except ImportError:
    import libpack
    import textures as tx
    import textures_placeholder as ph

REPO_TABLE = os.path.join('src', 'graphics', 'menu_alias_atlas.h')
TITLE_BG = 'cddata/menu/bg/title_BG003.TXM'
WARNING_BASE, WARNING_COUNT = 0x520100, 8
TITLE_IDS = (0x520000, 0x520001)


def repo_root():
    here = os.path.dirname(os.path.abspath(__file__))
    return os.path.normpath(os.path.join(here, '..', '..', '..'))


def alias_records(header=None):
    """({child id: (pack, slot)}) from the ELF-derived tables of menu_alias_atlas.h (pack 'us' | 'fj' | 'lect')"""
    with open(header or os.path.join(repo_root(), REPO_TABLE)) as f:
        txt = f.read()
    out = {}
    for var, pack in (('kUsRecs', 'us'), ('kFjRecs', 'fj'), ('kLectRecs', 'lect')):
        m = re.search(r'%s\[\]\s*=\s*\{(.*?)\};' % var, txt, re.S)
        if not m:
            raise ValueError('%s not found in %s' % (var, header or REPO_TABLE))
        for slot, rid in re.findall(r'\{\s*(\d+)\s*,\s*(0x[0-9a-fA-F]+)\s*\}', m.group(1)):
            out[int(rid, 16)] = (pack, int(slot))
    return out


PACKS = {'us': 'cddata/menu/menu_mem_us.dat', 'fj': 'cddata/menu/menu_mem_fj.dat', 'lect': 'cddata/2d/lect_mem.dat'}


def _slot_image(pc_tree, cache, pack, slot):
    if pack not in cache:
        with open(os.path.join(pc_tree, PACKS[pack]), 'rb') as f:
            b = f.read()
        cache[pack] = (b, tx.dat_entries(b))
    b, ents = cache[pack]
    return tx.to_rgba8(tx.decode_txm(b, ents[slot][0])[1])


def _txm_file(pc_tree, rel):
    with open(os.path.join(pc_tree, rel), 'rb') as f:
        return tx.to_rgba8(tx.decode_txm(f.read(), 0)[1])


def _resize(img, w, h):
    from . import textures_oracle as orc
    return orc.resize_bilinear(img, w, h)


def _child(cid, x, y, w, h, centre=None):
    return dict(id=cid, bounds=[(x, y, w, h)], centers=[centre] if centre else None, flags=6 if centre else 4)


def dia_thumb(pc_tree, records, cache):
    """-> (children, images, (w, h)) of DiaThumb.atx"""
    kids, imgs = [], {}
    for n, cid in enumerate(range(0x510001, 0x510022)):
        if cid in records:
            img = _slot_image(pc_tree, cache, *records[cid])
        else:                                       # 0x51000e: no replace-table entry: marked placeholder
            img = np.dstack([ph.marked_pattern(56, 40), np.full((40, 56), 255, np.uint8)])
        h, w = img.shape[:2]
        kids.append(_child(cid, (n % 9) * 56, (n // 9) * 40, w, h))
        imgs[cid] = img
    return kids, imgs, (512, 160)


def option_menu(pc_tree, records, cache):
    """-> (children, images, (w, h)) of OptionMenu.atx: the children packed (1 px gutter) into a 512 wide sheet"""
    ids = list(range(0x510100, 0x510129))
    imgs = {}
    for cid in ids:
        if cid in records:
            imgs[cid] = _slot_image(pc_tree, cache, *records[cid])
        else:                                                   # no table entry: marked placeholder, rectangle of its neighbours (48 x 50)
            imgs[cid] = np.dstack([ph.marked_pattern(48, 50), np.full((50, 48), 255, np.uint8)])
    placed, heights = libpack.pack([(cid, imgs[cid].shape[1], imgs[cid].shape[0]) for cid in ids], 512, gutter=1)
    kids = [_child(p.key, p.x, p.y, p.w, p.h) for p in placed]
    return kids, imgs, (512, max(8, heights[0]))


def title_menu(pc_tree):
    """-> (children, images, (w, h)) of TitleMenu.atx"""
    band = np.zeros((39, 328, 4), np.uint8)
    band[:, :, 3] = 255
    strip = _title_strip(pc_tree)
    if strip is not None:
        sh, sw = strip.shape[:2]
        band[:sh, :sw] = strip[:39, :328]
    pic = _title_picture(pc_tree)
    kids = [_child(TITLE_IDS[0], 0, 0, 328, 39, (0, 0)), _child(TITLE_IDS[1], 0, 40, 748, 420, (0, 0))]
    return kids, {TITLE_IDS[0]: band, TITLE_IDS[1]: pic}, (1024, 464)


def _title_strip(pc_tree):
    try:
        with open(os.path.join(pc_tree, 'cddata/menu/title_mem.dat'), 'rb') as f:
            b = f.read()
        ents = tx.dat_entries(b)
        return tx.to_rgba8(tx.decode_txm(b, ents[3][0])[1])           # 304 x 24 PUSH START BUTTON
    except Exception:
        return None


def _title_picture(pc_tree):
    img = _resize(_txm_file(pc_tree, TITLE_BG), 748, 420)
    img[:, :, 3] = 255
    try:
        with open(os.path.join(pc_tree, 'cddata/menu/title_mem.dat'), 'rb') as f:
            b = f.read()
        logo = tx.to_rgba8(tx.decode_txm(b, tx.dat_entries(b)[0][0])[1])    # 336 x 210 logo, alpha cut-out
        a = logo[:, :, 3:4].astype(np.float32) / 255.0
        h, w = logo.shape[:2]
        reg = img[20:20 + h, 24:24 + w, :3].astype(np.float32)
        img[20:20 + h, 24:24 + w, :3] = np.rint(reg * (1 - a) + logo[:, :, :3] * a).astype(np.uint8)
    except Exception:
        pass
    return img


def warning(pc_tree):
    """-> (children, images, (w, h)) of Warning.atx: 8 marked 1280 x 720 pages, no PC counterpart"""
    kids = [_child(WARNING_BASE + n, (n % 3) * 1280, (n // 3) * 720, 1280, 720) for n in range(WARNING_COUNT)]
    return kids, {}, (4096, 2016)


def build(pc_tree, header=None, arm_children=None):
    """{file name: (children, images, (w, h))} of the four files.  arm_children = {file name: descriptor table} (ARM metadata, `textures_placeholder.
    load_ui_children`): when given, the child ids / rectangles / centres of those files are the ARM's, the pictures are placed into them by id."""
    records = alias_records(header)
    cache = {}
    out = {'DiaThumb.atx': dia_thumb(pc_tree, records, cache), 'OptionMenu.atx': option_menu(pc_tree, records, cache),
           'TitleMenu.atx': title_menu(pc_tree), 'Warning.atx': warning(pc_tree)}
    if arm_children:
        for name, kids in arm_children.items():
            if name in out:
                _k, imgs, size = out[name]
                out[name] = (kids, _fit_images(kids, imgs), size)
    return out


def _fit_images(kids, imgs):
    """stretch the PC picture of a child to the ARM child's rectangle when the sizes differ"""
    out = {}
    for c in kids:
        img = imgs.get(c['id'])
        if img is None:
            continue
        bw, bh = c['bounds'][0][2], c['bounds'][0][3]
        out[c['id']] = img if img.shape[:2] == (bh, bw) else _resize(img, bw, bh)
    return out


def ui_files(pc_tree, header=None, arm_children=None):
    """{file name: bytes} of the four ui atlases"""
    spec = build(pc_tree, header, arm_children)
    return ph.ui_atx_files({n: s[0] for n, s in spec.items()}, {n: s[1] for n, s in spec.items()}, {n: s[2] for n, s in spec.items()})
