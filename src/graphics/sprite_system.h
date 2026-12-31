// sprite_system.h — byte-exact port of the 2D sprite system.
//
// Original (dgf, ARM little-endian):
//   procSprMove   @0x0020db60 — per-frame 2D sprite interpolation (lerp)
//   procSprAttach @0x0020d988 — attach objects to (base + delta) positions
//   procSprShade  @0x0020df3c — shade chain copy (prev object body -> each object)
//
// All three are called per-frame from the task drivers (GameTask, MenuTask,
// EndingTask, startDemo, mapViewer3, testProcess). Pure state — no GL.
//
// ── procSprMove data layout ─────────────────────────────────────────────
// The `sprmove` pool (0x6ec124) is an array of `sprmovemax` SprMoveEntry
// records (see native_ports.h: the original 32-bit entry is 0x38 bytes,
// widened to 0x40 here for 8-byte pointers). procSprMove walks every entry
// and advances the live ones (active && !done) toward their target:
//
//   mode 0 — exponential lerp:  cur += ((float)tgt - cur) * factor
//   mode 1 — linear lerp:       cur += (tgt - cur) * step / totalSteps
//                (integer division; step++ each frame; done latches when
//                 step reaches totalSteps)
//
// The integer output pointers (pX/pY) receive floatToInt(cur) each frame.
// In mode 0, done latches when both outputs equal the target; in mode 1,
// when step reaches totalSteps.

#pragma once

#include "gamelogic/core_types.h"
#include "gamelogic/native_ports.h"
#include <cstring>
#include "ptr_width.h"
#include "sprattach_entry.h"  // SprAttachGroup / SprAttachSub (the widened attach records)

namespace dgf {
namespace gfx {

// 0x20db60 procSprMove() — per-frame 2D sprite interpolation. Walks the
// sprmove pool; for each live entry (active && !done) advances it toward its
// target (mode 0 exponential / mode 1 linear) and writes the integer outputs
// through the widened pX/pY pointers.
inline void procSprMove() {
    auto* s = nativeGameSession();
    if (!s || !s->sprmove) return;
    const int max = s->sprmovemax;
    if (max < 1) return;
    auto* slot = static_cast<SprMoveEntry*>(s->sprmove);
    // (2026-11-01, temp) DGF_SLIDE_DBG: the grade-row slide positions (the
    // panel rows' entrySprMoveSlowdown progress — the fine-diff's rows 3-4
    // lag investigation).
    static const bool slideDbg = std::getenv("DGF_SLIDE_DBG") != nullptr;
    static int slideDbgF = 0;
    const bool slidePrint = slideDbg && (++slideDbgF % 30) == 0;
    for (int i = 0; i < max; ++i) {
        auto* e = &slot[i];
        if (e->active == 0) continue;   // f30: not live
        if (e->done == 1) continue;     // f34: already done
        if (slidePrint)
            std::fprintf(stderr, "[slide] slot=%d curX=%.1f tgtX=%d curY=%.1f tgtY=%d factor=%.2f\n",
                         i, e->curX, e->tgtX, e->curY, e->tgtY, e->factor);
        if (e->mode == 1) {
            // Mode 1: linear lerp over totalSteps frames (integer division).
            const int newIX = e->curIX + ((e->tgtX - e->curIX) * e->step) / e->totalSteps;
            const int newIY = e->curIY + ((e->tgtY - e->curIY) * e->step) / e->totalSteps;
            e->curX = static_cast<float>(newIX);  // f00
            e->curY = static_cast<float>(newIY);  // f04
            *e->pX = floatToInt(e->curX);         // *pX
            *e->pY = floatToInt(e->curY);         // *pY
            if (e->step == e->totalSteps) {
                e->curIX = *e->pX;                // f1c
                e->done = 1;                       // f34
                e->curIY = *e->pY;                // f20
            } else {
                e->step = e->step + 1;            // f0c
            }
        } else if (e->mode == 0) {
            // Mode 0: exponential lerp toward the target.
            const float newCurX = e->curX + (static_cast<float>(e->tgtX) - e->curX) * e->factor;
            const float newCurY = e->curY + (static_cast<float>(e->tgtY) - e->curY) * e->factor;
            e->curX = newCurX;                    // f00
            e->curY = newCurY;                    // f04
            *e->pX = floatToInt(newCurX);         // *pX
            *e->pY = floatToInt(newCurY);         // *pY
            if (*e->pX == e->tgtX && *e->pY == e->tgtY)
                e->done = 1;                      // f34
        }
        // (mode not 0 or 1: no processing — matches the original fall-through)
    }
}

// 0x20d988 procSprAttach() attach records: SprAttachGroup / SprAttachSub, the
// widened host layouts, are defined in sprattach_entry.h (included above).

// 0x20d988 procSprAttach() — attach objects to (base + delta) positions.
// Iterates `sprattachmax` attach-groups. For each group with count > 0, walks
// `count` sub-entries; when obj && flag, sets obj->+0x18 = base_x + dx and
// obj->+0x1c = base_y + dy.
inline void procSprAttach() {
    auto* s = nativeGameSession();
    if (!s) return;
    const int n = s->sprattachMax;
    if (n <= 0) return;
    auto* group = reinterpret_cast<SprAttachGroup*>(s->sprattachPool);
    if (!group) return;
    for (int g = 0; g < n; ++g, ++group) {
        if (group->count <= 0) continue;
        auto* sub = reinterpret_cast<SprAttachSub*>(group->sub_ptr);
        if (!sub) continue;
        const int baseX = group->base_x;
        const int baseY = group->base_y;
        for (int k = 0; k < group->count; ++k, ++sub) {
            int* obj = reinterpret_cast<int*>(sub->obj);
            if (!obj || sub->flag == 0) continue;
            obj[0x1c / 4] = sub->dy + baseY;   // obj->+0x1c
            obj[0x18 / 4] = baseX + sub->dx;   // obj->+0x18
        }
    }
}

// ── procSprShade data layout ─────────────────────────────────────────────
// `initSprShade(n)` allocates n groups; `sprshade` is the start pointer and
// `sprshadeEnd` the end pointer (= sprshade + n * group-size). The driver
// walks group-by-group from sprshade to sprshadeEnd.
//
// The ORIGINAL group is 0xe8 bytes with 32-bit pointers:
//     +0x78 (slot 30)   head/base object pointer (also the active gate)
//     +0x7c (slot 31+i) record i's object pointer, i in 0..j-1
//     +0xdc (slot 55)   j — the record count
// On the x86-64 reimplementation the pointer fields widen to 8 bytes (see the
// struct below): the 0x78 leading fields are kept, head widens, the 24 record
// pointers widen (pushing the count to +0x140). The record capacity (24)
// matches the original's +0x7c..+0xdc span. Only the pointer storage width
// differs from the original; the copy algorithm is byte-exact.
struct SprShadeGroup {
    uint8_t  pad[0x78];   // +0x00..+0x77 (leading fields; not read by procSprShade)
    void*    head;        // +0x78 (base object pointer; non-null = active)
    void*    rec[24];     // +0x80..+0x13f (record object pointers)
    int32_t  count;       // +0x140 (record count; was +0xdc in the 32-bit layout)
    uint8_t  padTail[4];  // +0x144..+0x147
};
static_assert(sizeof(SprShadeGroup) == 0x78 + 25 * kPtr + 8,
              "SprShadeGroup = pad(0x78) + head + 24 recs (25 ptrs) + count(4) + padTail(4)");

// 0x20df3c procSprShade() — the shade chain copy. For each active group, the
// objects are shifted down the chain: record i (processed in DECREASING order,
// i = j-1 .. 0) is overwritten with the 0x78-byte body of record (i-1)'s object
// (record 0 from the head), while keeping its own +0x08 and +0x30..+0x3c.
// Because the loop runs high-to-low, each object copies the ORIGINAL body of the
// previous object (not a value already shifted this frame).
// Diagnostic sentinel: the backdrop sprite pointer (set by the sync-shot
// probe; procSprShade prints when it touches it).
inline void* bpSentinelSprite = nullptr;

inline void procSprShade() {
    auto* s = nativeGameSession();
    if (!s || !s->sprshade) return;
    auto* g = static_cast<SprShadeGroup*>(s->sprshade);
    const auto* end = static_cast<const SprShadeGroup*>(s->sprshadeEnd);
    while (g < end) {
        if (g->head) {
            const int j = g->count;
            if (j > 0) {
                for (int i = j - 1; i >= 0; --i) {
                    auto* obj = static_cast<uint32_t*>(g->rec[i]);
                    auto* src = static_cast<uint32_t*>(i == 0 ? g->head : g->rec[i - 1]);
                    if (!obj || !src) continue;
                    if (bpSentinelSprite &&
                        (obj == reinterpret_cast<uint32_t*>(bpSentinelSprite) ||
                         src == reinterpret_cast<uint32_t*>(bpSentinelSprite)))
                        std::fprintf(stderr, "[bpshade] g=%p i=%d head=%p obj=%p src=%p\n",
                                     (void*)g, i, (void*)g->head, (void*)obj, (void*)src),
                        std::fflush(stderr);
                    const uint32_t o8  = obj[0x08 / 4];
                    const uint32_t o30 = obj[0x30 / 4];
                    const uint32_t o34 = obj[0x34 / 4];
                    const uint32_t o38 = obj[0x38 / 4];
                    const uint32_t o3c = obj[0x3c / 4];
                    std::memcpy(obj, src, 0x78);   // copy 120-byte body
                    obj[0x08 / 4] = o8;
                    obj[0x30 / 4] = o30;
                    obj[0x34 / 4] = o34;
                    obj[0x38 / 4] = o38;
                    obj[0x3c / 4] = o3c;
                }
            }
        }
        ++g;
    }
}

}  // namespace gfx
}  // namespace dgf
