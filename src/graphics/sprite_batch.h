// sprite_batch.h — the DAL sprite immediate batch + the retained-node GC.
//
// Byte-exact ports from the Ghidra decompiles:
//   DALSpriteAdd     (0x19b5ac) — the command push.
//   DALSpriteDrawStart (0x19b414) — the per-frame retained-node GC pass.
//
// DALSpriteAdd pushes a DALSpriteCommand (0x44 bytes; the layout lives in
// sprite_drain.h) into SpriteCommandList (std::vector<DALSpriteCommand>):
//   1. end == cap  -> the _M_emplace_back_aux growth push.
//   2. end != 0    -> the fast field copy, end += 0x44.
//   3. end == 0 (&& end != cap) -> the original advances the end pointer
//      WITHOUT copying (end = begin + 0x44). Unreachable under the vector
//      invariants (cap > 0 implies a buffer); documented, not modeled.
// The original's vector header is {begin@+0, end@+4, cap@+8}; the port's
// std::vector preserves the observable semantics of branches 1/2.
//
// DALSpriteDrawStart is the per-frame GC, NOT the GPU flush (the actual
// consumer is DALSpriteExecCommand, 0x19d244 — a later unit):
//   For every SpriteMap entry (the retained node lists):
//     - hash the 0x18-byte key (ALCalcHash), look it up in UseSpriteMap
//       with the ALHashPool three-way bucket protocol (0 = miss ->
//       0xffffffff; the sign bit = the direct slot >>1; else the chain);
//     - the found entry's useCount (+0x18) = the nodes consumed this frame;
//     - every node index in [useCount, listSize) is queued:
//       SpriteDestroyItemList gets the 0x18-byte key image (the original
//       copies the entry base = the key as the DALSpriteItem), and
//       SpriteDestroyIdxList gets the u32 node index;
//     - a use-map miss (unreachable for legitimate keys — DALSpriteDraw
//       inserts the use entry at creation) is modeled as useCount = 0
//       (destroy the whole list; the original reads [pool-0xc] garbage).
//   Then every UseSpriteMap entry's useCount resets to 0.

#pragma once

#include "draw_family.h"
#include "sprite_drain.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace dgf::gfx::spritebatch {

using dgf::gfx::spritedrain::SpriteCommand;
// ── The batch list (SpriteCommandList) ───────────────────────────────────────
inline std::vector<SpriteCommand>& SpriteCommandList() {
    static std::vector<SpriteCommand> v;
    return v;
}

// DALSpriteAdd (0x19b5ac). The three branch shapes are documented above;
// branches 1 and 2 are observably the same push in the port (the growth is
// opaque inside std::vector), branch 3 is unreachable.
inline void DALSpriteAdd(const SpriteCommand& cmd) {
    auto& list = SpriteCommandList();
    // The original tests end == cap FIRST (the growth path), then end != 0
    // (the fast copy). Both push; the port keeps one push.
    list.push_back(cmd);
}

// ── The destroy queues ───────────────────────────────────────────────────────
// SpriteDestroyItemList: the 0x18-byte key images (the original copies the
// SpriteMap entry base — the 24-byte DrawKey — as the DALSpriteItem).
inline std::vector<dgf::gfx::drawfamily::DrawKey>& SpriteDestroyItemList() {
    static std::vector<dgf::gfx::drawfamily::DrawKey> v;
    return v;
}
// SpriteDestroyIdxList: the u32 node indices paired with the keys above.
inline std::vector<uint32_t>& SpriteDestroyIdxList() {
    static std::vector<uint32_t> v;
    return v;
}

// The pending frame draws: the (node, command) VALUES captured at the
// flush (the complete state — the node-draw-time state is stale by the
// property-application ordering). The frame build consumes and clears.
struct SpriteDrawRec {
    uintptr_t node = 0;
    SpriteCommand cmd{};
    // Per-vertex colour quad (hudsp::polyDrain, sortPoly 0x1ae0d0 bit 13 records, DGF_POLY_GRADIENT_QUAD): `corner` = the batch writer draws the record's rectangle
    // (the box placement of cmd: posX / posY, scaleX / scaleY of the 1 x 1 white page) as the two triangles of DALPrimDraw 0x19da24 primType 2, T1 = (V0, V1, V3) with
    // the colours {c0, c1, c3} and T2 = (V0, V2, V3) with {c0, c2, c3}, V0 .. V3 = top-left, top-right, bottom-left, bottom-right, c0 .. c3 = cornerColor[0 .. 3]
    // (RGBA floats, the record colours rec[0x1c] / [0x28] / [0x34] / [0x40] * 2/255 clamped to 1.0). The record sorts in the batch like any other (cmd.depth).
    // A plain sprite / box leaves `corner` false and cornerColor unused (cmd.color* is its one flat colour).
    bool corner = false;
    float cornerColor[4][4] = {};
};
inline std::vector<SpriteDrawRec>& SpritePendingDraws() {
    static std::vector<SpriteDrawRec> v;
    return v;
}

// DALSpriteDrawStart (0x19b414) — the retained-node GC.
inline void DALSpriteDrawStart(bool /*any*/) {
    namespace df = dgf::gfx::drawfamily;
    auto& smap = df::SpriteMap();
    auto& umap = df::UseSpriteMap();

    // The retained walk.
    for (uint32_t i = 0; i < smap.size; ++i) {
        const auto& entry = smap.entryAt(i);
        // The use-map lookup with the pool protocol (poolFind).
        const uint32_t uidx = df::poolFind(umap, entry.key);
        // The original reads the use count at entry+0x18; a miss reads
        // [pool-0xc] garbage — modeled as 0 (the whole list is stale).
        const uint32_t useCount =
            (uidx != 0xFFFFFFFF) ? umap.entryAt(uidx).useCount : 0;
        const uint32_t listSize = static_cast<uint32_t>(entry.nodes.size());
        for (uint32_t idx = useCount; idx < listSize; ++idx) {
            SpriteDestroyItemList().push_back(entry.key);
            SpriteDestroyIdxList().push_back(idx);
        }
    }
    // The use-count reset: every use-map entry back to 0.
    for (uint32_t i = 0; i < umap.size; ++i) {
        umap.entryAt(i).useCount = 0;
    }
}

// ── The ALHashPool entry removal (the swap-with-last compaction) ─────────────
// Decoded from DALSpriteExecCommand's removal sequence (0x19d30c+):
// unregister the entry's bucket slot, move entry[last] -> entry[idx] (the
// key, the node list, the use count), re-register the moved entry under its
// hash byte, pop. The original also compacts the chain pools
// (ALArrayBaseImp::Remove on 0x6cace0/0x6cb100/0x6cb118/0x6cb538); the port
// leaves emptied chains in place (the lookups skip them — semantically
// equivalent, documented).
template <typename Key>
inline void poolRemove(drawfamily::ALHashPool<Key>& pool, uint32_t idx) {
    const uint32_t last = pool.size - 1;
    auto unregister = [&pool](uint32_t h, uint32_t which) {
        const uint64_t b = pool.buckets[h];
        if (b == 0) return;
        if (b & drawfamily::ALHashPool<Key>::kDirect) {
            if ((uint32_t)(b >> 1) == which) pool.buckets[h] = 0;
            return;
        }
        auto& c = pool.chainAt((uint32_t)b - 1);
        for (uint32_t i = 0; i < c.count; ++i) {
            if (c.slots[i] == which) {
                c.slots.erase(c.slots.begin() + i);
                c.count--;
                break;
            }
        }
    };
    const uint32_t hIdx =
        drawfamily::s_hash(pool.entryAt(idx).key.bytes(), Key::kSize) & 0xFFu;
    unregister(hIdx, idx);
    if (idx != last) {
        // The move-last-into-idx (the original's ALMemCopyFunc of the entry
        // + the hash-byte array fixup).
        auto& dst = pool.entryAt(idx);
        auto& src = pool.entryAt(last);
        const uint32_t hLast =
            drawfamily::s_hash(src.key.bytes(), Key::kSize) & 0xFFu;
        dst.key = src.key;
        dst.nodes = src.nodes;
        dst.useCount = src.useCount;
        unregister(hLast, last);
        // Re-register idx under the moved entry's hash byte.
        const uint64_t b = pool.buckets[hLast];
        if (b == 0) {
            pool.buckets[hLast] = ((uint64_t)idx << 1) | drawfamily::ALHashPool<Key>::kDirect;
        } else if (b & drawfamily::ALHashPool<Key>::kDirect) {
            const uint32_t other = (uint32_t)(b >> 1);
            auto& c = pool.chains.emplace_back(
                typename drawfamily::ALHashPool<Key>::Chain{});
            c.slots = {other, idx};
            c.count = 2;
            pool.buckets[hLast] = (uint64_t)pool.chains.size();
        } else {
            auto& c = pool.chainAt((uint32_t)b - 1);
            c.slots.push_back(idx);
            c.count++;
        }
    }
    pool.entries.pop_back();
    pool.size--;
}

// ── The SpBase init (the sprite-base node) ───────────────────────────────────
// The original lazily creates ALPosture + ALNodeImp (0x78) and parents it to
// ALSceneImp::_SystemScene, then sizes it: the sprite virtual screen is 600
// wide; the base scale = the screen height * (1/420) (0.0023809525), and the
// x offset centers it: (width - scale*600) * 0.5. The engine objects are
// seams; the math is exact.
inline uintptr_t g_spBase = 0;  // SpBase (0x6cb160)
inline constexpr float kSpriteVirtualWidth = 600.0f;
inline constexpr float kSpriteBaseScaleDenom = 420.0f;  // 1/420 = 0.0023809525

struct SpBaseSeams {
    uintptr_t (*create)() = nullptr;                 // ALPosture+ALNodeImp::Create
    void (*addChildToSystemScene)(uintptr_t) = nullptr;  // the vtable+0xf4 call
    void (*getScreenSize)(float* w, float* h) = nullptr; // the screen imp pairs
    void (*setScale)(uintptr_t, float) = nullptr;
    void (*setXOffset)(uintptr_t, float) = nullptr;  // the prop[3] store
    void (*setDrawEnable)(uintptr_t) = nullptr;      // the |0x21 / |0x40 bits
};
inline SpBaseSeams& spBaseSeams() {
    static SpBaseSeams s;
    return s;
}

inline void InitSpBase() {
    if (g_spBase != 0) return;
    auto& s = spBaseSeams();
    if (!s.create) return;  // the engine layer not bound yet; retry next frame
    g_spBase = s.create();
    if (s.addChildToSystemScene) s.addChildToSystemScene(g_spBase);
    float w = 0.0f, h = 0.0f;
    if (s.getScreenSize) s.getScreenSize(&w, &h);
    const float scale = h * (1.0f / kSpriteBaseScaleDenom);
    if (s.setScale) s.setScale(g_spBase, scale);
    if (s.setXOffset) s.setXOffset(g_spBase, (w - scale * kSpriteVirtualWidth) * 0.5f);
    if (s.setDrawEnable) s.setDrawEnable(g_spBase);
}

// ── The command flush (part C) ───────────────────────────────────────────────
// Per command: DALSpriteDraw(screen, tex, crop, scale) (the retained map),
// then the property application: pos (+0x10/+0x14), the crop pair (+0x18/
// +0x1c — the node's +0x1c slot +0x28 block {a,b,0}, created 0x10 when
// absent), the color (cmd+0x20, 4 floats — the vtable+0x1ac), the prio
// (basePrio + depth*4096 — the vtable+0x194 + the store), the scale (only
// when != 1.0), the rotation (only when != 0), the flagMask (vtable+0x1d8).
// Then SpriteCommandList clears.
struct FlushSeams {
    void (*setPosition)(uintptr_t node, float x, float y) = nullptr;
    void (*setCropPair)(uintptr_t node, float a, float b) = nullptr;
    void (*setColor)(uintptr_t node, const float rgba[4]) = nullptr;
    void (*setPrio)(uintptr_t node, float depthX4096) = nullptr;
    void (*setRot)(uintptr_t node, int32_t rot) = nullptr;
    void (*setFlagMask)(uintptr_t node, uint32_t mask) = nullptr;
    int32_t (*getBaseDrawPrio)(uintptr_t node) = nullptr;
};
inline FlushSeams& flushSeams() {
    static FlushSeams s;
    return s;
}

// The engine node-release seam (ALUpdaterImp::Destroy).
inline void (*s_destroySpriteNode)(uintptr_t node) = nullptr;

// ── The retained unused nodes of the last tick (DGF_SPRITE_GHOST=0 opts out) ─────────────────────────────────────────────────────────────────────────────
// A DALSpriteDraw node is keyed by {screen, texture, crop rect, scale} (draw_family.h DrawKey = the 0x18 bytes DALSpriteExecCommand 0x19d244 hashes). A sprite
// whose key changes every tick (a label wiping in: the scale in the key is the wipe) is flushed on a NEW node each tick, and the node of the previous key stays
// alive and drawn for one more frame: the destroy queue only takes it at the next DALSpriteDrawStart 0x19b414 (nodes beyond the key's use count), the node draws
// with the properties of its last flush. The original's recorded frames show it (tools/lane/orig_gldt_2d.sh trans stops tt_165 .. tt_185 of the title -> TOP
// series: each wiping title label is drawn twice, the second record one wipe step narrower, drawn before the same-depth sprites; completes at the tick the scale
// reaches 1; a label that was not drawn the tick before has none). The port flushed the live commands only.
// Default ON (DGF_SPRITE_GHOST=0 restores the live commands only): after the flush of a tick the alive unused nodes (index >= this tick's use count of their key)
// are added with the command of their last flush, in their previous flush order, ahead of the live commands (equal depth sorts them first). Measured on the
// title -> TOP series (47 gate stops, tools/lane/dsd2d_series.py, shift -1): the title sub labels 66 -> 78 of 78 records exact, the title rings 177 -> 180 of 180
// (the chain's tail nodes freed one tick late), the credit coin's digits 14 -> 16 of 16 (their scale pops), one more parked offscreen record: 18 original-only
// records become exact matches, no new port-only record, no matched record changes (local/research/leftovers_2d_2026-11-11.md). The exact order of
// equal-priority nodes in the original (the ALNodeImp child order after the destroy compaction) is not reproduced, only the records and their place before
// the same-depth live sprites, which is what the three recorded families show.
inline int& ghostForce() { static int v = -1; return v; }   // tests: 0 / 1 overrides the environment, -1 = DGF_SPRITE_GHOST (default on)
inline bool ghostEnabled() {
    if (ghostForce() >= 0) return ghostForce() != 0;
    static const bool on = [] { const char* e = std::getenv("DGF_SPRITE_GHOST"); return !(e && *e == '0'); }();
    return on;
}
struct GhostNodeState {
    SpriteCommand cmd{};
    uint64_t seq = 0;       // the flush sequence number: orders the ghosts like the previous tick's commands
};
inline std::unordered_map<uintptr_t, GhostNodeState>& ghostLastFlush() {
    static std::unordered_map<uintptr_t, GhostNodeState> m;
    return m;
}

inline void DALSpriteExecCommand() {
    if (std::getenv("DGF_MENU_GEOM")) {
        static int execCount = 0;
        ++execCount;
        if (execCount <= 8 || execCount % 60 == 0)
            std::fprintf(stderr, "[exec] DALSpriteExecCommand call #%d, cmdlist=%zu\n",
                execCount, SpriteCommandList().size());
        std::fflush(stderr);
    }
    namespace df = dgf::gfx::drawfamily;
    auto& smap = df::SpriteMap();
    auto& umap = df::UseSpriteMap();
    auto& destroyedItems = SpriteDestroyItemList();
    auto& destroyedIdx = SpriteDestroyIdxList();
    auto& fs = flushSeams();

    // Part A: the destroy-queue drain — walk BACKWARD (the highest index
    // first keeps the earlier indices valid under the truncation).
    for (size_t n = destroyedItems.size(); n-- > 0;) {
        const auto& key = destroyedItems[n];
        const uint32_t nodeIdx = destroyedIdx[n];
        const uint32_t sidx = df::poolFind(smap, key);
        if (sidx == 0xFFFFFFFF) continue;  // the original's miss = the noop
        auto& entry = smap.entryAt(sidx);
        const uintptr_t node =
            (nodeIdx < entry.nodes.size()) ? entry.nodes[nodeIdx] : 0;
        // The can-destroy gate: [updater->gap0->+0x38]->+0x824 == 0 —
        // the seam decides (the port's engine layer binds it; unbound =
        // can destroy).
        const bool canDestroy = true;
        if (canDestroy) {
            // ALUpdaterImp::Destroy(this) — the engine seam (the sprite
            // object release) is the host's node lifecycle; the port's
            // destroy records the node handle for the host.
            if (s_destroySpriteNode) s_destroySpriteNode(node);
            ghostLastFlush().erase(node);
            if (nodeIdx == 0) {
                // The full removal in BOTH maps (the decoded compaction).
                poolRemove(smap, sidx);
                const uint32_t uidx = df::poolFind(umap, key);
                if (uidx != 0xFFFFFFFF) poolRemove(umap, uidx);
            } else {
                // The node-list truncation to nodeIdx (the decoded shrink;
                // the _M_default_append grow case pads with nulls).
                if (nodeIdx > entry.nodes.size()) {
                    entry.nodes.resize(nodeIdx, 0);
                } else {
                    entry.nodes.resize(nodeIdx);
                }
            }
        }
    }
    destroyedItems.clear();
    destroyedIdx.clear();

    // Part B: the SpBase lazy init.
    InitSpBase();

    // Part C: the command flush. The draw-family guard: the flush calls
    // DALSpriteDraw (the seam derefs) — with the draw seams unbound (the
    // pre-renderer state) the flush would null-call; skip the flush (the
    // commands drop — the safe no-op), keep the GC result.
    auto& list = SpriteCommandList();
    if (!df::s_createSprite) {
        list.clear();
        SpritePendingDraws().clear();
        return;
    }
    auto& pending = SpritePendingDraws();
    pending.clear();
    static uint64_t flushSeq = 0;
    const bool ghosts = ghostEnabled();
    for (const auto& cmd : list) {
        // DALSpriteExecCommand 0x19d244 (Binary Ninja, the flush loop): DALSpriteDraw(cmd[0], cmd[4], &cmd+8, &cmd+0x34) - the key's ALXYWH is the 8 bytes at cmd+8,
        // the four u16 {field08, field0a, width, height} (rec[0x28], rec[0x2c], rec[0x20], rec[0x24]), NOT the crop pair at cmd+0x18 (that one goes to the node's ALDraw
        // rect, the setCropPair seam below). A sprite whose height changes every tick (the life widget's partial icon: procLife 0x1d1254 writes rec[0x24] = fillH) gets a new
        // node each tick and so draws once more with last tick's height; a sprite whose crop changes at a constant rect keeps its node. Measured in the departure intro (orig-only
        // 24x22 records of ev 405 .. 440: one per tick, the previous tick's partial icon; tools/lane/seq_sprdump_cmp.py). DGF_SPRITE_KEY_RECT=0 restores the crop-pair key.
        static const bool keyRect = [] { const char* e = std::getenv("DGF_SPRITE_KEY_RECT"); return !(e && *e == '0'); }();
        float crop[2] = {cmd.cropW, cmd.cropH};
        if (keyRect) {
            const uint16_t xywh[4] = {cmd.field08, cmd.field0a, cmd.width, cmd.height};
            std::memcpy(crop, xywh, sizeof(crop));
        }
        const float scale[2] = {cmd.scaleX, cmd.scaleY};
        const uintptr_t node =
            df::DALSpriteDraw(cmd.winMaterialID, cmd.texHandle, crop, scale);
        pending.push_back({node, cmd});   // the VALUES (the cmd copied)
        if (ghosts) ghostLastFlush()[node] = GhostNodeState{cmd, ++flushSeq};
        if (std::getenv("DGF_MENU_GEOM")) {
            auto& last = pending.back();
            std::fprintf(stderr, "[pend] node=%zx w=%u h=%u cw=%.0f ch=%.0f sx=%.3f sy=%.3f px=%.0f py=%.0f\n",
                last.node, last.cmd.width, last.cmd.height, last.cmd.cropW, last.cmd.cropH,
                last.cmd.scaleX, last.cmd.scaleY, last.cmd.posX, last.cmd.posY);
            std::fflush(stderr);
        }
        if (fs.setPosition) fs.setPosition(node, cmd.posX, cmd.posY);
        if (fs.setCropPair) fs.setCropPair(node, cmd.cropW, cmd.cropH);
        if (fs.setColor) {
            const float rgba[4] = {cmd.colorR, cmd.colorG, cmd.colorB, cmd.colorA};
            fs.setColor(node, rgba);
        }
        if (fs.setPrio) {
            const int32_t base = fs.getBaseDrawPrio ? fs.getBaseDrawPrio(node) : 0;
            fs.setPrio(node, (float)base + cmd.depth * 4096.0f);
        }
        if (cmd.scaleX != 1.0f || cmd.scaleY != 1.0f) {
            if (df::s_setScale) df::s_setScale(node, cmd.scaleX, cmd.scaleY);
        }
        if (cmd.rotation != 0 && fs.setRot) fs.setRot(node, cmd.rotation);
        if (fs.setFlagMask) fs.setFlagMask(node, cmd.flagMask);
    }
    list.clear();
    if (ghosts) {
        // the alive unused nodes: index >= the use count of their key after this flush (DALSpriteDraw counted the uses)
        std::vector<const GhostNodeState*> stale;
        std::vector<SpriteDrawRec> ghostRecs;
        for (uint32_t i = 0; i < smap.size; ++i) {
            const auto& entry = smap.entryAt(i);
            const uint32_t uidx = df::poolFind(umap, entry.key);
            const uint32_t used = (uidx != 0xFFFFFFFF) ? umap.entryAt(uidx).useCount : 0;
            for (uint32_t idx = used; idx < entry.nodes.size(); ++idx) {
                const auto it = ghostLastFlush().find(entry.nodes[idx]);
                if (it == ghostLastFlush().end()) continue;
                ghostRecs.push_back({entry.nodes[idx], it->second.cmd});
                stale.push_back(&it->second);
            }
        }
        if (!ghostRecs.empty()) {
            std::vector<size_t> order(ghostRecs.size());
            for (size_t i = 0; i < order.size(); ++i) order[i] = i;
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return stale[a]->seq < stale[b]->seq; });
            std::vector<SpriteDrawRec> merged;
            merged.reserve(ghostRecs.size() + pending.size());
            for (size_t i : order) merged.push_back(ghostRecs[i]);
            merged.insert(merged.end(), pending.begin(), pending.end());
            pending.swap(merged);
        }
    }
    if (std::getenv("DGF_MENU_GEOM")) {
        auto& pv = SpritePendingDraws();
        for (size_t i = 0; i < pv.size() && i < 6; ++i)
            std::fprintf(stderr, "[pd] node=0x%zx w=%u h=%u px=%.1f py=%.1f\n",
                pv[i].node, pv[i].cmd.width, pv[i].cmd.height, pv[i].cmd.posX, pv[i].cmd.posY);
        std::fflush(stderr);
    }
    // The pending recs stay for the frame build (the renderer's
    // writeSpriteBatchPackets); the frame build clears them.
}

}  // namespace dgf::gfx::spritebatch
