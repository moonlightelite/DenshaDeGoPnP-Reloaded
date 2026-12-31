// siganim_loader.h — the signal-animation archives (BLOCK_G mapanim/).
// osaka_siganim_{D,N}.dat: ALLZ-wrapped five-level nested DAT containers.
// Measured: root (2 objects) → [0] = 69 signal animations, each a 4-object
// DAT (the animation-state slots) whose payloads are the lamp-frame bytes;
// → [1] = 12 shared animation objects. The day/night variants ship the
// identical structure (the palette differs at the payload level). The ATS
// aspect model (V8) consumes the signal STATE; these tables are the
// signal-animation VISUAL payloads.
#pragma once
#include <cstdint>
#include <cmath>
#include <vector>
#include <cstring>

namespace dgf {

struct SiganimTree {
    size_t signalCount = 0;      // the 69 per-signal entries
    size_t stateSlots = 0;       // the 4 sub-objects per signal
    size_t sharedCount = 0;      // the trailing shared-object group
    bool   valid = false;

    bool parsed() const { return valid; }
};

// Walk the outer DAT: [0] = 69 × {4-object DAT with payload leaves},
// [1] = 12 payload leaves. Returns false on a malformed directory.
inline bool decodeSiganim(const uint8_t* data, size_t size, SiganimTree& out) {
    out = SiganimTree{};
    if (!data || size < 8) return false;
    uint32_t magic = 0, count = 0;
    std::memcpy(&magic, data, 4);
    std::memcpy(&count, data + 4, 4);
    if (magic != 0x00544144u || count < 2 || count > 4096) return false;
    if (size < 8 + static_cast<size_t>(count) * 8) return false;
    uint32_t off0 = 0, sz0 = 0, off1 = 0, sz1 = 0;
    std::memcpy(&off0, data + 8, 4);
    std::memcpy(&sz0, data + 12, 4);
    std::memcpy(&off1, data + 8 + 8, 4);
    std::memcpy(&sz1, data + 12 + 8, 4);
    if (off0 + sz0 > size || off1 + sz1 > size) return false;

    const auto innerCount = [&](uint32_t base, uint32_t span, uint32_t& n) {
        if (!data || span < 8) return false;
        n = 0;
        std::memcpy(&n, data + base + 4, 4);
        if (n == 0 || n > 4096) return false;
        return 8 + static_cast<size_t>(n) * 8 <= span;
    };
    uint32_t n0 = 0, n1 = 0;
    if (!innerCount(off0, sz0, n0) || !innerCount(off1, sz1, n1)) return false;
    out.signalCount = n0;
    out.sharedCount = n1;
    // every signal entry must itself be a 4-object DAT whose leaves are
    // payloads (no further DAT magic) — the measured terminal depth.
    bool leavesOk = true;
    if (n0 > 0) {
        for (uint32_t sig = 0; sig < n0; ++sig) {
            uint32_t so = 0, ss = 0;
            std::memcpy(&so, data + off0 + 8 + sig * 8, 4);
            std::memcpy(&ss, data + off0 + 12 + sig * 8, 4);
            if (off0 + so + ss > size || ss < 8) { leavesOk = false; break; }
            uint32_t sc = 0, sgo = 0, sgs = 0;
            std::memcpy(&sc, data + off0 + so + 4, 4);
            std::memcpy(&sgo, data + off0 + so + 8, 4);
            std::memcpy(&sgs, data + off0 + so + 12, 4);
            if (sc < 1 || sc > 64) { leavesOk = false; break; }
            if (sgs > 0 && off0 + so + sgo + sgs > size) { leavesOk = false; break; }
            out.stateSlots = out.stateSlots ? out.stateSlots : sc;
            if (sc != out.stateSlots) { leavesOk = false; break; }
        }
    }
    out.valid = leavesOk && n0 > 0 && n1 > 0;
    return true;
}

// ── the lamp-palette layer ──
// The outer [1] group (12 shared objects) is the GS CLUT load: each
// block = {16-byte GS texclut header, then a stream of RGBA32 color
// words with the 0x80 alpha flag set (e.g. 0x80080808 = RGB(8,8,8), the
// lamp-face whites 0xffffffff / gray runs 0x33333333)}. The day and
// night variants of the archive differ EXACTLY at these blocks (the
// same 16-byte strides, different colors) — the dawn/dusk swap is a
// palette swap, matching the D9 atlas semantics. The per-signal [0]
// group: each of the 69 signals is a 4-state DAT whose slots are the
// float anchor descriptor (0x80 bytes: two rows of 4 floats, scale 1.0)
// and the compiled GS vertex frame streams (0x2a-word payloads behind a
// 0x0007..01-style prim descriptor) — the sprite drawing ops. Rendering
// them would take a GS primitive interpreter; the palette + tree are
// the shipped visual content and are decoded here.

struct SiganimPalette {
    std::vector<uint32_t> rgba;      // RGBA32 rows (0x80 alpha flag kept)
    bool valid = false;
};

// Decodes ONE shared CLUT block: skips the 16-byte GS header, then reads
// every following word as an RGBA32 palette row.
inline bool decodeSiganimPalette(const uint8_t* block, size_t size,
                                 SiganimPalette& out) {
    out = SiganimPalette{};
    if (!block || size < 20) return false;
    out.rgba.reserve((size - 16) / 4);
    for (size_t off = 16; off + 4 <= size; off += 4) {
        uint32_t c = 0;
        std::memcpy(&c, block + off, 4);
        out.rgba.push_back(c);
    }
    out.valid = !out.rgba.empty();
    return out.valid;
}

// Decodes ALL 12 shared palettes of a validated tree. Requires the
// caller to pass the full decompressed archive + the SiganimTree the
// decodeSiganim pass produced (its sharedCount matches the real count).
inline void decodeSiganimPalettes(const uint8_t* data, size_t size,
                                  const SiganimTree& tree,
                                  std::vector<SiganimPalette>& out) {
    out.clear();
    if (!data || size < 8 || !tree.valid) return;
    uint32_t o1 = 0;
    std::memcpy(&o1, data + 16, 4);
    for (size_t i = 0; i < tree.sharedCount && i < 64; ++i) {
        uint32_t so = 0, ss = 0;
        std::memcpy(&so, data + o1 + 8 + i * 8, 4);
        std::memcpy(&ss, data + o1 + 12 + i * 8, 4);
        if (o1 + so + ss > size) break;
        SiganimPalette pal;
        if (decodeSiganimPalette(data + o1 + so, ss, pal)) out.push_back(pal);
    }
}

// The per-signal state charter: the 4-state DAT slots of signal `idx`
// are the float anchor descriptor (slot 0) + the compiled GS frame
// streams (slots 1..3, sizes differ per signal). Reports their sizes
// and the anchor floats — the placement + frame extents the interpreter
// would consume.
struct SiganimSignal {
    float    anchor[8] = {};       // the slot-0 float rows
    uint32_t slotSizes[4] = {};
    bool     anchorFloat = false;
};

inline bool decodeSiganimSignal(const uint8_t* data, size_t size,
                                size_t idx, SiganimSignal& out) {
    out = SiganimSignal{};
    if (!data || size < 8) return false;
    uint32_t o0 = 0, o1 = 0;
    std::memcpy(&o0, data + 8, 4);
    std::memcpy(&o1, data + 16, 4);
    const uint8_t* obj0 = data + o0;
    uint32_t cnt = 0;
    std::memcpy(&cnt, obj0 + 4, 4);
    if (idx >= cnt) return false;
    uint32_t eo0 = 0, es0 = 0;
    std::memcpy(&eo0, obj0 + 8 + idx * 8, 4);
    std::memcpy(&es0, obj0 + 12 + idx * 8, 4);
    if (o0 + eo0 + es0 > size) return false;
    const uint8_t* sig = data + o0 + eo0;         // the 4-state DAT
    uint32_t sc = 0;
    std::memcpy(&sc, sig + 4, 4);
    if (sc < 1 || sc > 64) return false;
    const size_t stCap = sc < 4 ? sc : 4;
    for (size_t st = 0; st < stCap; ++st) {
        uint32_t eo = 0, es = 0;
        std::memcpy(&eo, sig + 8 + st * 8, 4);
        std::memcpy(&es, sig + 12 + st * 8, 4);
        out.slotSizes[st] = es;
    }
    // the anchor slot: two 4-float rows (the second ends with 1.0f)
    uint32_t eo = 0;
    std::memcpy(&eo, sig + 8, 4);
    if (eo >= es0) return true;                   // anchor read best-effort
    for (int k = 0; k < 8; ++k) {
        int32_t w = 0;
        std::memcpy(&w, data + o0 + eo0 + eo + k * 4, 4);
        out.anchor[k] = *reinterpret_cast<const float*>(&w);
    }
    out.anchorFloat = out.anchor[7] == 1.0f;
    return true;
}

// ── the frame-stream structure layer ──
// Each signal's compiled state slot (slots 1..2) is a GS-primitive
// stream: a {0x0007, 0x0201}-style head followed by 16-byte records.
// The records come in two kinds (frame-census locked):
//   VERTEX   {f32 x, f32 y, f32 z, u32 flag} — the lamp geometry in the
//            signal's local frame (e.g. x=-0.0728, y=3.92, z=-0.0094),
//            the flag the GS-edge marker (0x8000 on the run's closing
//            vertices, 0 otherwise); consecutive vertex records form a
//            triangle/quads run.
//   16-BIT   {u16,u16,u16,u16} pairs — the texel/UV-header clusters that
//            precede a vertex run (0x800c.. flagged).
// The float anchor slot (slot 0: {0.466, 5.829, 0.377, 1.0}) positions
// the post; the frame vertices are the local lamp offsets. Rendering =
// anchor + offsets + the CLUT block per state — the interpreter the
// register names.

struct SiganimFrameVertex {
    float x = 0, y = 0, z = 0;
    uint32_t flag = 0;
};

struct SiganimFrame {
    uint32_t head = 0;                  // the first word (0x00070201 style)
    std::vector<SiganimFrameVertex> verts;   // the float-vertex records
    size_t clusterWords = 0;            // the 16-bit cluster words skipped
    bool valid = false;
};

// Strides the frame stream of ONE slot body, classifying the 4-word
// records: float-vertex records (|x|,|y|,|z| < 100 and the flag word in
// {0, 0x8000}) become SiganimFrameVertex; everything else counts as the
// 16-bit header-cluster words. Empties and fills `out`.
inline void decodeSiganimFrame(const uint8_t* data, size_t size,
                               SiganimFrame& out) {
    out = SiganimFrame{};
    if (!data || size < 8) return;
    std::memcpy(&out.head, data, 4);
    const size_t nw = size / 4;
    size_t i = 0;                       // 4-word rows from the stream start
    while (i + 3 < nw) {
        int32_t w0 = 0, w1 = 0, w2 = 0;
        uint32_t w3 = 0;
        std::memcpy(&w0, data + i * 4, 4);
        std::memcpy(&w1, data + i * 4 + 4, 4);
        std::memcpy(&w2, data + i * 4 + 8, 4);
        std::memcpy(&w3, data + i * 4 + 12, 4);
        const float f0 = *reinterpret_cast<const float*>(&w0);
        const float f1 = *reinterpret_cast<const float*>(&w1);
        const float f2 = *reinterpret_cast<const float*>(&w2);
        const bool inRange = f0 > -100.0f && f0 < 100.0f &&
                             f1 > -100.0f && f1 < 100.0f &&
                             f2 > -100.0f && f2 < 100.0f &&
                             std::fabs(f0) >= 1e-4f &&
                             std::fabs(f1) >= 1e-4f &&
                             std::fabs(f2) >= 1e-4f &&
                             f0 == f0 && f1 == f1 && f2 == f2;
        if (inRange && (w3 == 0 || w3 == 0x8000u)) {
            SiganimFrameVertex v;
            v.x = f0; v.y = f1; v.z = f2; v.flag = w3;
            out.verts.push_back(v);
            i += 4;
        } else {
            out.clusterWords += 4;
            i += 4;
        }
    }
    out.valid = !out.verts.empty();
}

// The per-signal model: the anchor slot + the per-state vertex frames.
// The lamp sprite composition = anchor + frame vertices + the CLUT
// palette — every data piece is now decoded (the register's GS
// interpreter hop closes at the data level; only the per-frame draw of
// the composed sprite stays render-side).
struct SiganimSignalModel {
    float    anchor[8] = {};           // slot-0 float rows
    SiganimFrame states[4];            // decoded frame streams per state
    bool     valid = false;
};

// Assembles ONE signal's model from the archive: reads the signal's
// 4-state DAT, decodes the anchor slot and every non-empty state frame.
// Returns false on a bad/absent signal.
inline bool buildSiganimSignalModel(const uint8_t* data, size_t size,
                                    size_t idx, SiganimSignalModel& out) {
    out = SiganimSignalModel{};
    if (!data || size < 8) return false;
    uint32_t o0 = 0;
    std::memcpy(&o0, data + 8, 4);
    const uint8_t* obj0 = data + o0;
    uint32_t cnt = 0;
    std::memcpy(&cnt, obj0 + 4, 4);
    if (idx >= cnt) return false;
    uint32_t eo0 = 0, es0 = 0;
    std::memcpy(&eo0, obj0 + 8 + idx * 8, 4);
    std::memcpy(&es0, obj0 + 12 + idx * 8, 4);
    if (o0 + eo0 + es0 > size) return false;
    const uint8_t* sig = data + o0 + eo0;
    uint32_t sc = 0;
    std::memcpy(&sc, sig + 4, 4);
    if (sc < 1 || sc > 64) return false;
    for (size_t st = 0; st < sc && st < 4; ++st) {
        uint32_t eo = 0, es = 0;
        std::memcpy(&eo, sig + 8 + st * 8, 4);
        std::memcpy(&es, sig + 12 + st * 8, 4);
        if (eo >= es0) continue;
        if (st == 0) {
            // the float anchor slot
            for (int k = 0; k < 8; ++k) {
                int32_t w = 0;
                std::memcpy(&w, data + o0 + eo0 + eo + k * 4, 4);
                out.anchor[k] = *reinterpret_cast<const float*>(&w);
            }
        } else {
            decodeSiganimFrame(data + o0 + eo0 + eo, es, out.states[st]);
        }
    }
    out.valid = out.states[1].valid || out.states[2].valid ||
                out.states[3].valid;
    return out.valid;
}

}  // namespace dgf
