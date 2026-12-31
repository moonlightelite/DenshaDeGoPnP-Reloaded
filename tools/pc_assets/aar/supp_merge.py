"""Supplement mode, part 1: merge a PC-built archive / atlas / ui sheet with the owner's ARM file (`pc_iso_to_arm_data.py --arm-data`).

Three granularities, each a pure function of two byte strings (the PC-built file and the ARM file), nothing else is read:

* `merge_atx`      TEXELS.  ETC1 / EC1A blocks are independent 4 x 4 units, so the merge works on the ENCODED streams: for every block
                   (EC1A: the colour stream and the alpha stream separately) the decoded PC block is compared with the decoded ARM block;
                   a PC block that deviates from the ARM decode by at most `Tol` is kept (provenance `pc`), every other block is the ARM
                   block copied verbatim (provenance `arm`); a block that is blank on both sides is `empty` (ARM bytes).  The ARM header
                   (ALTX + ALIG, 0x38 bytes) is kept unchanged.  With `prefer='arm'` (or Tol 0 on a different build) the result is the
                   ARM atlas byte for byte.
* `merge_archive`  ENTRIES.  The ARM directory is the template: for every ARM entry the caller's `decide(arm_entry, pc_entry)` says `pc`
                   (keep the PC-built entry), `arm` (the ARM entry, stored bytes and flags verbatim: never re-compressed) or `skip`
                   (an ARM-only entry the original cannot reach); entries the PC build made that the ARM does not have are kept.  The
                   archive is written with libaar (bit-exact ALAR writer, directory order = `Aar.sort`), the container fields
                   (archive flags, high-id flag, whole-file ALLZ) are the ARM file's.
* `merge_ui`       CHILDREN of an ALTX sheet with a BGRA image (the four Plug & Play UI files): the ARM file is the base (descriptor
                   table and pixels), the pixels of the children `decide` hands to the PC are replaced by the PC-built sheet's.

numpy only (libetc when available for the codec; the pure-Python fallback is far slower).
"""

import os
import struct
import sys

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

from aar import libaar, libetc  # noqa: E402


class SuppError(ValueError):
    pass


class Tol:
    """Per-block tolerance of the texel merge, in 8-bit levels.  A PC block is kept when, in its decoded 4 x 4 texels, no channel differs from
    the ARM decode by more than `max_diff` and the root mean square over the 48 values is at most `rms`.  The alpha stream is judged by
    `alpha_max` (and `alpha_rms`) on the alpha texels."""

    def __init__(self, max_diff=32, rms=12.0, alpha_max=32, alpha_rms=12.0):
        self.max_diff, self.rms, self.alpha_max, self.alpha_rms = max_diff, rms, alpha_max, alpha_rms

    def key(self):
        return '%g/%g/%g/%g' % (self.max_diff, self.rms, self.alpha_max, self.alpha_rms)

    @classmethod
    def parse(cls, s):
        if s is None or s == '':
            return cls()
        v = [float(x) for x in str(s).replace(',', '/').split('/') if x != '']
        if len(v) == 1:
            return cls(v[0], v[0] * 0.375, v[0], v[0] * 0.375)
        return cls(*v)


EXACT = Tol(0, 0.0, 0, 0.0)           # only identical blocks are taken from the PC build


# ---------------------------------------------------------------------------------------------------------------------
# ALTX / ALIG atlas files
# ---------------------------------------------------------------------------------------------------------------------
class Atx:
    """A parsed ETC1 / EC1A atlas file (the shape libetc.build_atx writes, also other child counts)."""

    def __init__(self, data):
        d = bytes(data)
        if d[:4] != b'ALTX':
            raise SuppError('not an ALTX file')
        imgoff = struct.unpack_from('<I', d, 8)[0]
        if d[imgoff:imgoff + 4] != b'ALIG' or d[imgoff + 4] != 1:
            raise SuppError('unsupported ALIG layout')
        self.fourcc = d[imgoff + 8:imgoff + 12]
        self.w, self.h = struct.unpack_from('<II', d, imgoff + 0x10)
        _mips, _, dataoff = struct.unpack_from('<HHI', d, imgoff + 0x18)
        self.start = imgoff + dataoff
        if self.fourcc not in (b'EC1A', b'ETC1'):
            raise SuppError('not an ETC1 / EC1A image: %r' % self.fourcc)
        n = libetc.etc1_size(self.w, self.h)
        k = 2 if self.fourcc == b'EC1A' else 1
        if len(d) < self.start + k * n:
            raise SuppError('truncated image')
        self.header = d[:self.start]
        self.streams = [d[self.start + i * n: self.start + (i + 1) * n] for i in range(k)]
        self.tail = d[self.start + k * n:]


def _blocks(stream, w, h):
    return np.frombuffer(stream, np.uint8).reshape(h // 4, w // 4, 8)


def _per_block(a, b, w, h, c):
    """(max abs diff, rms) per 4 x 4 block of two decoded images (h, w, c) / (h, w)"""
    d = a.astype(np.int16) - b.astype(np.int16)
    d = d.reshape(h // 4, 4, w // 4, 4, c) if c > 1 else d.reshape(h // 4, 4, w // 4, 4, 1)
    mx = np.abs(d).max(axis=(1, 3, 4))
    ms = np.sqrt((d.astype(np.float32) ** 2).mean(axis=(1, 3, 4)))
    return mx, ms


def _blank(img, w, h, c, thr):
    """per block: every value <= thr"""
    v = img.reshape(h // 4, 4, w // 4, 4, c) if c > 1 else img.reshape(h // 4, 4, w // 4, 4, 1)
    return v.max(axis=(1, 3, 4)) <= thr


def merge_stream(pc_stream, arm_stream, w, h, channels, max_diff, rms, prefer='pc', trace=None):
    """Block merge of one ETC1 stream.  `channels` 3 = colour, 1 = the red channel of the alpha stream.
    -> (merged stream bytes, dict(total, pc, arm, empty, identical, taken_pc_diff...)).  `trace` (a list, optional; the ARM pack maker
    uses it): receives one dict with the per-block masks `same`, `ok`, `empty`, `blank_pc` (all (h / 4, w / 4) bool arrays) and `mx` (the max channel deviation per block) of the merge."""
    bw, bh = w // 4, h // 4
    total = bw * bh
    if prefer == 'arm' or pc_stream is None:
        return bytes(arm_stream), dict(total=total, pc=0, arm=total, empty=0, identical=total, same=0, dev_max=0, dev_rms=0.0)
    pcb, armb = _blocks(pc_stream, w, h), _blocks(arm_stream, w, h)
    same = (pcb == armb).all(axis=2)
    dp = np.frombuffer(libetc.decode_etc1(pc_stream, w, h, channels=channels), np.uint8)
    da = np.frombuffer(libetc.decode_etc1(arm_stream, w, h, channels=channels), np.uint8)
    dp = dp.reshape(h, w, channels) if channels > 1 else dp.reshape(h, w)
    da = da.reshape(h, w, channels) if channels > 1 else da.reshape(h, w)
    mx, rm = _per_block(dp, da, w, h, channels)
    if max_diff <= 0 and rms <= 0:
        ok = same                       # tolerance 0 = byte identity (blocks with an equal decode but other bytes come from the ARM)
    else:
        ok = same | ((mx <= max_diff) & (rm <= rms))
    # blank on both sides: no content from either source; the ARM bytes (the bytes are usually equal anyway)
    thr = 8 if channels > 1 else 0
    blank_pc = _blank(dp, w, h, channels, thr)
    empty = _blank(da, w, h, channels, thr) & blank_pc
    if trace is not None:
        trace.append(dict(same=same, ok=ok, empty=empty, blank_pc=blank_pc, mx=mx))
    use_pc = ok & ~empty
    out = np.where(use_pc[:, :, None], pcb, armb)
    out = np.ascontiguousarray(out).tobytes()
    taken = use_pc & ~same
    st = dict(total=total, pc=int(use_pc.sum()), arm=int((~use_pc & ~empty).sum()), empty=int(empty.sum()),
              identical=int((out_eq(out, arm_stream, bw, bh)).sum()), same=int(same.sum()),
              dev_max=int(mx[taken].max()) if taken.any() else 0,
              dev_rms=float(np.sqrt((rm[taken] ** 2).mean())) if taken.any() else 0.0)
    return out, st


def out_eq(out, arm_stream, bw, bh):
    a = np.frombuffer(out, np.uint8).reshape(bh, bw, 8)
    b = np.frombuffer(arm_stream, np.uint8).reshape(bh, bw, 8)
    return (a == b).all(axis=2)


def merge_atx(pc_atx, arm_atx, tol=None, prefer='pc', trace=None):
    """Texel-level merge of two atlas files of the same id.  -> (atx bytes, stats); stats['kind'] 'merged' | 'arm' (the PC build is absent or has
    other dimensions / format: the ARM file is taken whole) with per-stream block counts under 'colour' / 'alpha'.  `trace`: a list that
    receives the per-stream block masks (see `merge_stream`)."""
    tol = tol or Tol()
    arm = Atx(arm_atx)
    pc = None
    if pc_atx is not None and prefer != 'arm':
        try:
            pc = Atx(pc_atx)
        except SuppError:
            pc = None
        if pc is not None and (pc.w, pc.h, pc.fourcc) != (arm.w, arm.h, arm.fourcc):
            pc = None
    if pc is None:
        n = (arm.w // 4) * (arm.h // 4)
        st = dict(kind='arm', w=arm.w, h=arm.h, fourcc=arm.fourcc.decode())
        for nm in ('colour', 'alpha')[:len(arm.streams)]:
            st[nm] = dict(total=n, pc=0, arm=n, empty=0, identical=n, same=0, dev_max=0, dev_rms=0.0)
        return bytes(arm_atx), st
    st = dict(kind='merged', w=arm.w, h=arm.h, fourcc=arm.fourcc.decode(), tol=tol.key())
    outs = []
    for i, nm in enumerate(('colour', 'alpha')[:len(arm.streams)]):
        if i == 0:
            s, ss = merge_stream(pc.streams[0], arm.streams[0], arm.w, arm.h, 3, tol.max_diff, tol.rms, trace=trace)
        else:
            s, ss = merge_stream(pc.streams[1], arm.streams[1], arm.w, arm.h, 1, tol.alpha_max, tol.alpha_rms, trace=trace)
        outs.append(s)
        st[nm] = ss
    return arm.header + b''.join(outs) + arm.tail, st


def sum_stats(rows):
    """total block counts of several merge_atx stats dicts: {'total', 'pc', 'arm', 'empty', 'identical'}"""
    t = dict(total=0, pc=0, arm=0, empty=0, identical=0)
    for r in rows:
        for nm in ('colour', 'alpha'):
            s = r.get(nm)
            if s:
                for k in t:
                    t[k] += s[k]
    return t


# ---------------------------------------------------------------------------------------------------------------------
# archives: entries
# ---------------------------------------------------------------------------------------------------------------------
def parse(data):
    return libaar.parse_aar(data)


def merge_archive(pc_bytes, arm_bytes, decide, name=''):
    """Entry-level merge.  decide(arm_entry, pc_entry or None) -> 'pc' | 'arm' | 'skip' (a 'pc' for an absent PC entry means 'arm').
    -> (bytes, {entry id: 'pc' | 'arm' | 'skip' | 'pc-extra'}, Aar of the result).  Entries are written by libaar in its directory order."""
    arm = arm_bytes if isinstance(arm_bytes, libaar.Aar) else libaar.parse_aar(arm_bytes)
    pc = libaar.parse_aar(pc_bytes) if pc_bytes is not None else libaar.Aar([], whole_allz=arm.whole_allz, hi_flag=arm.hi_flag)
    pce = {}
    for e in pc.entries:
        pce.setdefault(e.id, e)
    res, why = [], {}
    for ae in arm.entries:
        pe = pce.get(ae.id)
        d = decide(ae, pe)
        if d == 'pc' and pe is None:
            d = 'arm'
        if isinstance(d, libaar.AarEntry):          # a ready-made entry (a texel merge): the ARM's name and flags
            why[ae.id] = 'merged'
            res.append(libaar.AarEntry(ae.id, ae.name, d.stored, flags=ae.flags, range_count=ae.range_count))
            continue
        why[ae.id] = d
        if d == 'pc':
            # the PC build's payload under the ARM's name (the PC pack headers lose the case of a few names) and flags
            res.append(libaar.AarEntry(pe.id, ae.name, pe.stored, flags=ae.flags, range_count=ae.range_count))
        elif d == 'arm':
            res.append(libaar.AarEntry(ae.id, ae.name, ae.stored, flags=ae.flags, range_count=ae.range_count))
    armids = {e.id for e in arm.entries}
    for pe in pc.entries:
        if pe.id not in armids:
            res.append(pe)
            why[pe.id] = 'pc-extra'
    skipped = any(v == 'skip' for v in why.values())
    out = libaar.Aar(res, archive_flags=arm.archive_flags, hi_flag=arm.hi_flag, whole_allz=arm.whole_allz,
                     low_id=None if skipped else arm.low_id, high_id=None if skipped else arm.high_id)
    out.sort()
    return libaar.build_aar(out), why, out


# ---------------------------------------------------------------------------------------------------------------------
# ui sheets (BGRA)
# ---------------------------------------------------------------------------------------------------------------------
def _alig(d):
    imgoff = struct.unpack_from('<I', d, 8)[0]
    if d[imgoff:imgoff + 4] != b'ALIG' or d[imgoff + 4] != 1:
        raise SuppError('unsupported ALIG layout')
    four = bytes(d[imgoff + 8:imgoff + 12])
    w, h = struct.unpack_from('<II', d, imgoff + 0x10)
    _m, _, dataoff = struct.unpack_from('<HHI', d, imgoff + 0x18)
    return four, w, h, imgoff + dataoff


def ui_children(body):
    """child descriptors of an ALTX body (see textures_oracle.parse_altx_children)"""
    from aar import textures_oracle as orc
    return orc.parse_altx_children(body)


def merge_ui(pc_body, arm_body, decide):
    """children-level merge of two decoded (not ALLZ-wrapped) BGRA ALTX sheets with the same dimensions and descriptor table.  decide(child,
    pc_pixels RGBA, arm_pixels RGBA) -> 'pc' | 'arm' (the child's first rectangle).  -> (body bytes, {child id: 'pc'|'arm'}, {child id: rms})"""
    af, aw, ah, ap = _alig(arm_body)
    pf, pw, ph, pp = _alig(pc_body)
    if af != b'BGRA' or pf != b'BGRA':
        raise SuppError('ui sheets are not BGRA')
    arm_px = np.frombuffer(arm_body, np.uint8, aw * ah * 4, ap).reshape(ah, aw, 4)
    pc_px = np.frombuffer(pc_body, np.uint8, pw * ph * 4, pp).reshape(ph, pw, 4)
    out = arm_px.copy()
    kids = ui_children(arm_body)
    pk = {k['id']: k for k in ui_children(pc_body)}
    why, rmsv = {}, {}
    for k in kids:
        x, y, w, h = k['bounds'][0]
        x1, y1 = min(x + w, aw), min(y + h, ah)
        a = arm_px[y:y1, x:x1]
        # the PC sheet may be a different size (its children are packed by the PC builder), but the child must sit at the same rectangle
        # inside it (the ARM table is used) and be whole there
        if k['id'] not in pk or tuple(pk[k['id']]['bounds'][0]) != (x, y, w, h) or x + w > pw or y + h > ph or (x1 - x, y1 - y) != (w, h):
            why[k['id']] = 'arm'
            continue
        p = pc_px[y:y1, x:x1]
        # BGRA -> RGBA for the caller
        pa, aa = p[:, :, [2, 1, 0, 3]], a[:, :, [2, 1, 0, 3]]
        rmsv[k['id']] = float(np.sqrt(((pa.astype(np.float32) - aa.astype(np.float32)) ** 2).mean())) if a.size else 0.0
        d = decide(k, pa, aa)
        why[k['id']] = d
        if d == 'pc':
            out[y:y1, x:x1] = p
    return arm_body[:ap] + out.tobytes() + arm_body[ap + aw * ah * 4:], why, rmsv
