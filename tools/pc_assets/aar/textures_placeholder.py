"""Clearly marked neutral placeholders for the ARM-only images (module B).

The ARM build ships some images that have no PC counterpart (the PLUG & PLAY logo, notice and warning
screens, controller drawings of the four `*.atx` files; a handful of re-authored effect textures and night
skies).  The faithful way to get them is `--fallback-arm-data`.  Without the ARM Data these generators make
images of the same size and format so that the rebuilt archives are complete and load:

  * `marked_pattern(w, h)`    : a neutral mid-grey field with a diagonal hatch and a border frame, easy to
                                recognise on screen as "placeholder, not the original art";
  * `glow(w, h, rgb)`         : a soft radial glow (alpha falloff) for the lens-flare / lamp sprites;
  * `ui_atx(w, h)`            : a complete `.atx` (ALTX container, one BGRA ALIG image, whole-file ALLZ) with a
                                single child 0 covering the image, or the `children` table you pass in.  The
                                ARM files carry a table of child resource ids and rectangles; those numbers
                                are ARM metadata, not derivable from the PC data, so the default placeholder
                                has ONE child.  The reimplementation tolerates that (a missing child id makes
                                the menu keep the PC pack's own PS2 texture: src/graphics/menu_alias_atlas.h
                                Pool::find returns false); the original binary's reaction is untested.

numpy only for the image generators; `ui_atx` needs allz.py for the wrapper.
"""

import struct

import numpy as np


def marked_pattern(w, h, base=96):
    """uint8 (h, w, 3): grey field, diagonal hatch every 16 texels, 2 px frame."""
    y, x = np.mgrid[0:h, 0:w]
    img = np.full((h, w, 3), base, np.uint8)
    hatch = ((x + y) % 32) < 3
    img[hatch] = base + 40
    frame = (x < 2) | (y < 2) | (x >= w - 2) | (y >= h - 2)
    img[frame] = 200
    return img


def glow(w, h, rgb=(255, 255, 255)):
    """(rgb uint8 (h, w, 3), alpha uint8 (h, w)): radial glow, full colour at the centre, alpha falling to 0."""
    y, x = np.mgrid[0:h, 0:w]
    r = np.sqrt(((x - (w - 1) / 2.0) / (w / 2.0)) ** 2 + ((y - (h - 1) / 2.0) / (h / 2.0)) ** 2)
    a = np.clip(1.0 - r, 0.0, 1.0) ** 2
    img = np.empty((h, w, 3), np.uint8)
    for c in range(3):
        img[:, :, c] = rgb[c]
    return img, np.rint(a * 255).astype(np.uint8)


def ui_atx(w, h, wrap=True, children=None, images=None):
    """Bytes of a placeholder .atx: ALTX header + children + ALIG BGRA image of w x h (see the module doc).

    children: [dict(id, bounds=[(x, y, w, h)], centers=[(cx, cy)] or None, flags=4|6)] -- the descriptor table
    (an ARM-side fact the caller has to supply; default: ONE child 0 covering the image).
    images: {child id: uint8 RGBA (bh, bw, 4)} real pixels (from the PC data, `aar.textures_ui`) pasted into the first bounds rectangle of the child
    instead of the hatched placeholder field."""
    if not children:
        children = [dict(id=0, bounds=[(0, 0, w, h)], centers=None, flags=4)]
    rgb = np.zeros((h, w, 3), np.uint8)
    alpha = np.zeros((h, w), np.uint8)
    for c in children:                                  # every child rectangle: hatched field with a frame, opaque
        img = (images or {}).get(c['id'])
        for (bx, by, bw, bh) in c['bounds']:
            if img is not None:
                ch, cw = min(bh, h - by, img.shape[0]), min(bw, w - bx, img.shape[1])
                if ch > 0 and cw > 0:
                    rgb[by:by + ch, bx:bx + cw] = img[:ch, :cw, :3]
                    alpha[by:by + ch, bx:bx + cw] = img[:ch, :cw, 3]
                continue
            sub = marked_pattern(bw, bh)
            ch, cw = min(bh, h - by), min(bw, w - bx)       # a child may reach beyond the image (Warning.atx, last row)
            if ch > 0 and cw > 0:
                rgb[by:by + ch, bx:bx + cw] = sub[:ch, :cw]
                alpha[by:by + ch, bx:bx + cw] = 255
    bgra = np.empty((h, w, 4), np.uint8)
    bgra[:, :, 0] = rgb[:, :, 2]
    bgra[:, :, 1] = rgb[:, :, 1]
    bgra[:, :, 2] = rgb[:, :, 0]
    bgra[:, :, 3] = alpha
    descs = []
    for c in children:
        nb = len(c['bounds'])
        flags = c.get('flags', 6 if c.get('centers') else 4)
        d = struct.pack('<IHBB', c['id'], nb, flags, 0)
        d += b''.join(struct.pack('<4H', *bd) for bd in c['bounds'])
        if flags & 2:
            d += b''.join(struct.pack('<2h', *ct) for ct in (c.get('centers') or [(0, 0)] * nb))
        descs.append(d)
    table_off = 12
    pos = (table_off + 2 * len(descs) + 3) & ~3          # the descriptors start 4-aligned (ARM: DiaThumb 0x50 for 33 children)
    offs = []
    for d in descs:
        offs.append(pos)
        pos += len(d)
    img_off = (pos + 31) & ~31
    # mode 1: every table entry is the delta from the previous descriptor (the first one from the file start)
    table = b''.join(struct.pack('<H', o - (offs[i - 1] if i else 0)) for i, o in enumerate(offs))
    head = b'ALTX' + struct.pack('<BBHI', 1, 0, len(descs), img_off) + table + b'\x00' * (offs[0] - (table_off + 2 * len(descs))) + b''.join(descs)
    head += b'\x00' * (img_off - len(head))
    alig = b'ALIG' + struct.pack('<BBH', 1, 1 if (alpha < 255).any() else 0, 0) + b'BGRA' + b'\x00' * 4 + struct.pack('<II', w, h) \
        + struct.pack('<HHI', 1, 32, 32)
    body = head + alig + bgra.tobytes()
    if wrap:
        import allz
        return allz.compress(body)
    return body


# the four Plug & Play specific files: name -> (width, height, ALLZ-wrapped like the ARM file)
UI_ATX = {
    'Warning.atx': (4096, 2016, True),       # the legal warning screens (8 children of 1280 x 720 in the ARM file)
    'TitleMenu.atx': (1024, 464, True),      # the title logo and notice
    'OptionMenu.atx': (512, 424, False),     # controller drawings, save / load icons, 32 train / diagram name plates
    'DiaThumb.atx': (512, 160, True),        # 33 line / train photographs of the diagram list
}


def ui_atx_files(children=None, images=None, sizes=None):
    """{file name: bytes} of the four .atx files; `children` = {file name: descriptor table}, `images` = {file name: {child id: RGBA}} (PC pixels,
    `aar.textures_ui`), `sizes` = {file name: (w, h)} overriding the default sheet size."""
    out = {}
    for name, (w, h, wrap) in UI_ATX.items():
        w, h = (sizes or {}).get(name, (w, h))
        out[name] = ui_atx(w, h, wrap=wrap, children=(children or {}).get(name), images=(images or {}).get(name))
    return out


def ui_children_from_arm(arm_data):
    """Dev time: {file name: descriptor table} read from the ARM `.atx` files (ids, rectangles, centres, flags: layout metadata, no
    pixels); `write_ui_table` stores it as JSON outside git."""
    import os
    import allz
    from . import textures_oracle as orc
    out = {}
    for name in sorted(UI_ATX):
        with open(os.path.join(arm_data, name), 'rb') as f:
            b = f.read()
        if allz.is_allz(b):
            b = allz.decompress(b)
        out[name] = [dict(id=k['id'], bounds=[tuple(x) for x in k['bounds']], centers=[tuple(x) for x in k['centers']] or None,
                          flags=k['flags']) for k in orc.parse_altx_children(b)]
    return out


def write_ui_table(children, path):
    """Dev time: write the descriptor tables as JSON (ARM layout metadata: keep the file OUTSIDE git, like the placement maps)."""
    import json
    with open(path, 'w') as f:
        json.dump({n: [dict(id=k['id'], bounds=[list(b) for b in k['bounds']], centers=[list(c) for c in k['centers']] if k['centers'] else None,
                            flags=k['flags']) for k in kids] for n, kids in sorted(children.items())}, f, indent=1)


def load_ui_children(path):
    """-> {file name: descriptor table} from `write_ui_table`'s JSON (the form `ui_atx_files` takes); {} when the file does not exist
    (the placeholders then have ONE child per file)."""
    import json
    import os
    if not path or not os.path.exists(path):
        return {}
    with open(path) as f:
        raw = json.load(f)
    return {n: [dict(id=k['id'], bounds=[tuple(b) for b in k['bounds']], centers=[tuple(c) for c in k['centers']] if k['centers'] else None,
                     flags=k['flags']) for k in kids] for n, kids in raw.items()}
