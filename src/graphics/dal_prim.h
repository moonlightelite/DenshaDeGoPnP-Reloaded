// src/graphics/dal_prim.h — DALPrimAdd + DALPrimDrawStart + DALPrimExecCommand
// (the prim command queue, the retained-mode GC, and the draw consumer), the
// 64-bit re-implementation of the original's prim command path.
//
// Source of truth: Ghidra program `dgf` —
//   * `DALPrimAdd` @ 0x19b814 (the `std::vector<DALPrimCommand>::emplace_back`
//     append; the command is 120 bytes = 0x78);
//   * `DALPrimDrawStart` @ 0x19b65c (the per-frame GC scan: walk PrimMap, and
//     for each entry whose use-count < node count, queue the unused nodes'
//     keys + indices in PrimDestroyItemList / PrimDestroyIdxList; then reset
//     every UsePrimMap use-count to 0);
//   * `DALPrimExecCommand` @ 0x19e17c (the GC apply: consume the destroy lists
//     in reverse, destroy each node's updater (if its use-count is 0), shrink
//     the PrimMap/UsePrimMap entries to the used node count (or remove the
//     entry when the last node goes); then dispatch each DALPrimCommand through
//     the already-ported DALPrimDraw + the node setup seams).
//
// 64-bit re-implementation: the retained maps (PrimMap / UsePrimMap) are the
// draw_family.h ALHashPool<PrimKey> (the same pools the already-ported
// DALPrimDraw uses, so the GC is consistent with the draw). The remove
// (swap-with-last + directory update) is the original's ALHashPoolItem::Remove
// + ALArrayBaseImp::Remove, re-implemented here over draw_family.h's pool
// public fields (the identical algorithm is also in al::ALHashPoolImp,
// al_hashpool.h — the standalone, testable AL class).
//
// THE DALPrimCOMMAND (120 bytes), field map per the decompile:
//   +0x00 screen (the DALPrimDraw screen token)
//   +0x04 point[8] (the 8-short ALPoint)
//   +0x14 primType (the DALPrimType)
//   +0x18 scale[2]
//   +0x20 texPtr (the vtable+0x1ac setup arg)
//   +0x30 color[16] (the 4 ALColors; primType 2 only)
//   +0x70 drawPriority (a float; -> base + (int)(prio*4096))
//   +0x74 rotation (an int; SetRot when nonzero)
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "draw_family.h"
#include "al_updater.h"

namespace dgf {
namespace gfx {

namespace df = ::dgf::gfx::drawfamily;

// ── The 120-byte prim command (the original's 32-bit layout, byte-exact) ────
// The fields are values (screen/point/scale/color) + the texPtr/rotation the
// consumer passes to seams (not dereferenced), so the 32-bit layout is kept.
struct DALPrimCommand {
    uint32_t screen;       // +0x00
    int16_t  point[8];     // +0x04
    int32_t  primType;     // +0x14
    float    scale[2];     // +0x18
    uint32_t texPtr;       // +0x20
    uint8_t  _gap[12];     // +0x24..0x2f
    float    color[16];    // +0x30
    float    drawPriority; // +0x70
    int32_t  rotation;     // +0x74
    static constexpr size_t kSize = 0x78;
    DALPrimCommand() {
        screen = 0; primType = 0; texPtr = 0; drawPriority = 0.0f; rotation = 0;
        for (int i = 0; i < 8; ++i) point[i] = 0;
        scale[0] = scale[1] = 0.0f;
        for (int i = 0; i < 16; ++i) color[i] = 0.0f;
        for (int i = 0; i < 12; ++i) _gap[i] = 0;
    }
};
static_assert(sizeof(DALPrimCommand) == 0x78, "DALPrimCommand must be 120 bytes");
static_assert(offsetof(DALPrimCommand, screen) == 0x00, "screen @ 0x00");
static_assert(offsetof(DALPrimCommand, point) == 0x04, "point @ 0x04");
static_assert(offsetof(DALPrimCommand, primType) == 0x14, "primType @ 0x14");
static_assert(offsetof(DALPrimCommand, scale) == 0x18, "scale @ 0x18");
static_assert(offsetof(DALPrimCommand, texPtr) == 0x20, "texPtr @ 0x20");
static_assert(offsetof(DALPrimCommand, color) == 0x30, "color @ 0x30");
static_assert(offsetof(DALPrimCommand, drawPriority) == 0x70, "drawPriority @ 0x70");
static_assert(offsetof(DALPrimCommand, rotation) == 0x74, "rotation @ 0x74");

// ── The queues (the original's process-globals) ─────────────────────────────
inline std::vector<DALPrimCommand>& primCommandList() {
    static std::vector<DALPrimCommand> l;
    return l;
}
inline void DALPrimAdd(const DALPrimCommand& cmd) { primCommandList().push_back(cmd); }
inline void clearPrimCommands() { primCommandList().clear(); }
inline size_t primCommandCount() { return primCommandList().size(); }

// The destroy lists (the GC's output, consumed by DALPrimExecCommand).
inline std::vector<df::PrimKey>& primDestroyItemList() {
    static std::vector<df::PrimKey> l;
    return l;
}
inline std::vector<uint32_t>& primDestroyIdxList() {
    static std::vector<uint32_t> l;
    return l;
}

// The node -> updater seam (the original's node+4 ALUpdaterImp indirection,
// re-abstracted). The host binds; the test returns a fixture updater per node.
inline al::ALUpdaterImp* (*s_primUpdater)(uintptr_t node) = nullptr;

// The node-setup seams (the original's vtable calls after DALPrimDraw).
inline void (*s_primNodeSetup)(uintptr_t node, uint32_t texPtr) = nullptr;  // vtable+0x1ac
inline int  (*s_baseDrawPrio)() = nullptr;                                // GetBaseDrawPrio
inline void (*s_primSetDrawPrio)(uintptr_t node, int prio) = nullptr;     // vtable+0x194
inline void (*s_primSetRot)(uintptr_t node, int32_t rot) = nullptr;       // SetRot

// ── The pool remove (ALHashPoolItem::Remove + ALArrayBaseImp::Remove) ───────
// Swap-with-last + directory update, over draw_family.h's ALHashPool public
// fields (the identical algorithm lives in al::ALHashPoolImp::remove).
template <typename Key>
void primPoolRemove(df::ALHashPool<Key>& pool, uint32_t idx) {
    using Pool = df::ALHashPool<Key>;
    if (pool.size == 0) return;
    const uint32_t last = pool.size - 1;
    const uint32_t idxHash = df::s_hash(pool.entries[idx].key.bytes(), Key::kSize) & 0xFFu;
    const uint32_t lastHash = df::s_hash(pool.entries[last].key.bytes(), Key::kSize) & 0xFFu;
    auto removeSlot = [&](uint32_t h, uint32_t slot) {
        uint64_t& b = pool.buckets[h];
        if (b & Pool::kDirect) {
            if ((b >> 1) == slot) b = 0;
        } else {
            auto& c = pool.chains[(uint32_t)b - 1];
            for (auto it = c.slots.begin(); it != c.slots.end(); ) {
                if (*it == slot) it = c.slots.erase(it);
                else ++it;
            }
            c.count = (uint32_t)c.slots.size();
            if (c.count == 0) b = 0;
            else if (c.count == 1) b = (c.slots[0] << 1) | Pool::kDirect;
        }
    };
    auto addSlot = [&](uint32_t h, uint32_t slot) {
        uint64_t& b = pool.buckets[h];
        if (b == 0) { b = (slot << 1) | Pool::kDirect; return; }
        if (b & Pool::kDirect) {
            const uint32_t existing = (uint32_t)(b >> 1);
            auto& c = pool.chains.emplace_back();
            c.slots = {existing, slot};
            c.count = 2;
            b = (uint64_t)pool.chains.size();
            return;
        }
        auto& c = pool.chains[(uint32_t)b - 1];
        c.slots.push_back(slot);
        c.count++;
    };
    removeSlot(idxHash, idx);
    if (idx != last) {
        pool.entries[idx] = std::move(pool.entries[last]);
        removeSlot(lastHash, last);
        addSlot(lastHash, idx);
    }
    pool.entries.pop_back();
    pool.size--;
}

// ── DALPrimDrawStart (0x19b65c) — the per-frame GC scan ─────────────────────
// Walks PrimMap; for each entry whose use-count < node count, queues the
// unused nodes' (key, index) for destruction; then resets every use-count.
inline void DALPrimDrawStart() {
    auto& pmap = df::PrimMap();
    auto& ump = df::UsePrimMap();
    auto& dItems = primDestroyItemList();
    auto& dIdx = primDestroyIdxList();
    for (uint32_t i = 0; i < pmap.size; ++i) {
        const auto& entry = pmap.entryAt(i);
        const uint32_t uidx = df::poolFind(ump, entry.key);
        if (uidx == 0xFFFFFFFF) continue;
        const uint32_t use = ump.entryAt(uidx).useCount;
        const uint32_t nodesSize = (uint32_t)entry.nodes.size();
        if (use < nodesSize) {
            for (uint32_t k = use; k < nodesSize; ++k) {
                dItems.push_back(entry.key);
                dIdx.push_back(k);
            }
        }
    }
    // Reset every use-count to 0 (the original walks UsePrimMap in reverse).
    for (uint32_t i = 0; i < ump.size; ++i) ump.entryAt(i).useCount = 0;
}

// ── DALPrimExecCommand (0x19e17c) — the GC apply + the draw dispatch ────────
// 1. Consume the destroy lists (reverse): destroy each node's updater (if its
//    use-count is 0); shrink the PrimMap/UsePrimMap entry to the used node
//    count, or remove it when the last node goes.
// 2. Dispatch each DALPrimCommand through DALPrimDraw + the node setup.
// 3. Clear the command list (the frame-boundary reset).
inline void DALPrimExecCommand() {
    auto& pmap = df::PrimMap();
    auto& ump = df::UsePrimMap();

    // 1. The GC apply (the destroy lists, in reverse).
    {
        auto& dItems = primDestroyItemList();
        auto& dIdx = primDestroyIdxList();
        for (int32_t i = (int32_t)dItems.size() - 1; i >= 0; --i) {
            const auto& key = dItems[i];
            const uint32_t nodeIdx = dIdx[i];
            const uint32_t pidx = df::poolFind(pmap, key);
            if (pidx == 0xFFFFFFFF) continue;
            // Destroy the node's updater (if its use-count is 0).
            if (s_primUpdater) {
                auto& entry = pmap.entryAt(pidx);
                if (nodeIdx < entry.nodes.size()) {
                    if (al::ALUpdaterImp* imp = s_primUpdater(entry.nodes[nodeIdx])) {
                        if (imp->canDestroy()) imp->destroy();
                    }
                }
            }
            // Shrink or remove the entry.
            if (nodeIdx == 0) {
                primPoolRemove(pmap, pidx);
                const uint32_t uidx = df::poolFind(ump, key);
                if (uidx != 0xFFFFFFFF) primPoolRemove(ump, uidx);
            } else {
                auto& entry = pmap.entryAt(pidx);
                if (nodeIdx < entry.nodes.size()) entry.nodes.resize(nodeIdx);
            }
        }
        dItems.clear();
        dIdx.clear();
    }

    // 2. The draw dispatch (each DALPrimCommand -> DALPrimDraw + setup).
    // The node path requires the AL prim-node creation seam (the ORIG's
    // ALPrimImp::Create, df::s_createPrim); when unbound the prim draw is
    // served by the GL packet path (writePrimPackets) instead — skip the
    // dispatch rather than fault on the null create call (the pools stay
    // empty, so the GC scan/apply no-op too).
    if (df::s_createPrim) {
    for (auto& c : primCommandList()) {
        const uintptr_t node =
            df::DALPrimDraw(c.screen, c.point, c.primType, c.scale, c.color);
        if (s_primNodeSetup) s_primNodeSetup(node, c.texPtr);
        const int prio = (s_baseDrawPrio ? s_baseDrawPrio() : 0) +
                         (int)(c.drawPriority * 4096.0f);
        if (s_primSetDrawPrio) s_primSetDrawPrio(node, prio);
        if ((c.scale[0] != 1.0f) || (c.scale[1] != 1.0f)) {
            if (df::s_setScale) df::s_setScale(node, c.scale[0], c.scale[1]);
        }
        if (c.rotation != 0) {
            if (s_primSetRot) s_primSetRot(node, c.rotation);
        }
    }

    }
    // 3. The frame-boundary reset.
    primCommandList().clear();
}

}  // namespace gfx
}  // namespace dgf
