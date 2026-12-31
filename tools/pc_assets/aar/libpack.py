"""Texture-atlas packer of the ARM atlases (module A): the closest rule found, and how well it explains the observed layouts.

The ARM atlases (`*TexD.aar` / `*TexN.aar` car atlases: one 2048 wide plane per archive, height a multiple of 8; `*Texture*` scene
atlases: 4096 wide planes up to 4096 high) have no per texture rectangles in their ALTX (one child, no bounds): the layout exists
only in the ALMS UVs.  Module B recovered the block rectangles by template matching (placement maps, schema in INTERFACES.md);
this module is the packer inferred from them:

    * every block is padded by a 1 px gutter (the block's edge texels replicated) and packed as a rectangle of (w + 2, h + 2);
    * rectangles are processed in the order  height descending, width descending, then a caller key ascending (the PC texture
      index explains most equal-size ties);
    * placement = MaxRects, "bottom left": among all free rectangles of the free list (holes included) the top-left corner with the
      smallest y, then the smallest x, that fits;
    * the plane height is the used height rounded up to a multiple of 8 (car atlases: 2048 x 200, 232, 264, ...).

Measured against B's confirmed car-atlas rectangles (186 archives, 12,185 rectangles, deduplicated by rectangle): with the packer
state re-synchronised to the observed positions after each item, 9,236 items (75.8 %) are placed exactly where the rule puts them and
602 more are explained by one missing rectangle in the observed list (B could not match every texture: crops, flat images);
2,347 (19.3 %) are not explained (mostly equal-size tie order, items missing in B's lists that sit at another y, and archives whose
list is too incomplete); 20 of 186 archives are explained completely, and for archives whose observed list is complete the layout
is reproduced exactly (Tok45_1TexD 46 of 46, Yam39_1TexD 49 of 49 positions from scratch).  The plain skyline variant explains
only 8,489.  The scene atlases (4096 wide) are NOT reproduced by this rule for equal-size rectangles (their order key is unknown),
so `pack` there gives a valid layout of the right shape, not the ARM's.  Plane overflow: rectangles that do not fit `max_height`
go to the next plane (first fit); the ARM grouping of scene textures into planes (D0 ... D5 hold different texture classes) is not
modelled.

Pure Python, standard library only.
"""

__all__ = ['Placed', 'pack', 'pack_classes', 'MaxRects']


class MaxRects:
    """Free-rectangle list; `find_bl` / `place` implement the bottom-left MaxRects heuristic."""

    def __init__(self, width, height):
        self.width = width
        self.height = height
        self.free = [(0, 0, width, height)]

    def find_bl(self, w, h):
        best = None
        for (x, y, fw, fh) in self.free:
            if w <= fw and h <= fh:
                k = (y, x)
                if best is None or k < best:
                    best = k
        return None if best is None else (best[1], best[0])

    def place(self, x, y, w, h):
        new = []
        for (fx, fy, fw, fh) in self.free:
            if x >= fx + fw or x + w <= fx or y >= fy + fh or y + h <= fy:
                new.append((fx, fy, fw, fh))
                continue
            if x > fx:
                new.append((fx, fy, x - fx, fh))
            if x + w < fx + fw:
                new.append((x + w, fy, fx + fw - (x + w), fh))
            if y > fy:
                new.append((fx, fy, fw, y - fy))
            if y + h < fy + fh:
                new.append((fx, y + h, fw, fy + fh - (y + h)))
        keep = []
        for i, a in enumerate(new):
            contained = False
            for j, b in enumerate(new):
                if i != j and b[0] <= a[0] and b[1] <= a[1] and b[0] + b[2] >= a[0] + a[2] and b[1] + b[3] >= a[1] + a[3] \
                        and (a != b or j < i):
                    contained = True
                    break
            if not contained:
                keep.append(a)
        self.free = keep


class Placed:
    """Result for one item: block position/size WITHOUT the gutter, plane index."""
    __slots__ = ('key', 'plane', 'x', 'y', 'w', 'h')

    def __init__(self, key, plane, x, y, w, h):
        self.key, self.plane, self.x, self.y, self.w, self.h = key, plane, x, y, w, h

    def __repr__(self):
        return 'Placed(%r plane %d at %d,%d %dx%d)' % (self.key, self.plane, self.x, self.y, self.w, self.h)


def pack(items, width, gutter=1, max_height=None, height_align=8):
    """Pack `items` = [(key, w, h)] (block sizes without gutter) into planes `width` wide.

    Returns (placements in input order, plane_heights).  `key` must be sortable; it breaks ties of equal rectangles (ascending).
    `max_height` None = one plane of unlimited height."""
    big = max_height or (1 << 20)
    order = sorted(range(len(items)), key=lambda i: (-(items[i][2] + 2 * gutter), -(items[i][1] + 2 * gutter), items[i][0]))
    planes = []
    used = []
    out = [None] * len(items)
    for i in order:
        key, w, h = items[i]
        rw, rh = w + 2 * gutter, h + 2 * gutter
        if rw > width or rh > big:
            raise ValueError('item %r does not fit a plane' % (key,))
        for pi, mr in enumerate(planes):
            p = mr.find_bl(rw, rh)
            if p is not None:
                break
        else:
            mr = MaxRects(width, big)
            planes.append(mr)
            used.append(0)
            pi = len(planes) - 1
            p = mr.find_bl(rw, rh)
        mr.place(p[0], p[1], rw, rh)
        used[pi] = max(used[pi], p[1] + rh)
        out[i] = Placed(key, pi, p[0] + gutter, p[1] + gutter, w, h)
    a = height_align
    heights = [(u + a - 1) // a * a for u in used]
    return out, heights


def pack_classes(items, width, max_height=4096, gutter=1, height_align=8):
    """Scene-atlas variant (W2, measured on the 58 map atlases): `items` = [(key, w, h, cls)] with a class per rectangle ('EC1A' = images with
    cut-out alpha, 'ETC1' = opaque).  ONE global sort (height desc, width desc, key), every rectangle goes to the first plane OF ITS CLASS that
    has room (bottom-left MaxRects, holes included), a new plane of that class is opened when none has; planes are numbered in order of
    creation (so the EC1A plane of a line sits at index 0 when the tallest rectangle is a cut-out, else at index 1 ...).

    Returns (placements in input order (Placed.plane = global plane index), [(cls, height)] per plane).  Reproduces the plane count / format
    sequence of Join, Yamanote A / B and Tokaido from module B's rectangle lists; the positions inside a plane are only the right shape (the tie
    key of equal-size scene rectangles is unknown, see local/research/pc_assets_aar_textures_w2_2026-11-12.md)."""
    order = sorted(range(len(items)), key=lambda i: (-(items[i][2] + 2 * gutter), -(items[i][1] + 2 * gutter), items[i][0]))
    planes = []              # [cls, MaxRects, used height]
    out = [None] * len(items)
    for i in order:
        key, w, h, cls = items[i]
        rw, rh = w + 2 * gutter, h + 2 * gutter
        if rw > width or rh > max_height:
            raise ValueError('item %r does not fit a plane' % (key,))
        pi = p = None
        for j, (pc, mr, _used) in enumerate(planes):
            if pc != cls:
                continue
            p = mr.find_bl(rw, rh)
            if p is not None:
                pi = j
                break
        if pi is None:
            planes.append([cls, MaxRects(width, max_height), 0])
            pi = len(planes) - 1
            p = planes[pi][1].find_bl(rw, rh)
        planes[pi][1].place(p[0], p[1], rw, rh)
        planes[pi][2] = max(planes[pi][2], p[1] + rh)
        out[i] = Placed(key, pi, p[0] + gutter, p[1] + gutter, w, h)
    a = height_align
    return out, [(c, (u + a - 1) // a * a) for c, _mr, u in planes]
