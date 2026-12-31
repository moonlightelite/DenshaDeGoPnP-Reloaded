// gfx_dal_prim_test.cpp — Tests for the prim command path
// (src/graphics/dal_prim.h): the byte-exact 120-byte DALPrimCommand, the
// DALPrimAdd append, and the retained-mode GC (DALPrimDrawStart's scan +
// DALPrimExecCommand's apply).
//
// The GC (the decompiled 0x19b65c / 0x19e17c): DALPrimDrawStart walks PrimMap;
// for each entry whose use-count < node count, it queues the unused nodes'
// (key, index) in the destroy lists, then resets every use-count. DALPrimExec
// Command consumes the lists in reverse, destroys each node's updater (if its
// use-count is 0), and shrinks the PrimMap entry to the used node count (or
// removes the entry when the last node goes). The pools are the draw_family.h
// ALHashPool<PrimKey> (the same pools DALPrimDraw uses, so the GC is consistent
// with the draw).

#include "../src/graphics/dal_prim.h"
#include "../src/graphics/draw_family.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;
namespace df = ::dgf::gfx::drawfamily;

// The hash + memcmp seams (bound for the GC's poolFind/poolInsert/remove).
static uint32_t fixtureHash(const uint8_t* p, size_t n) {
    uint32_t h = 0x811C9DC5u;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 0x01000193u; }
    return h;
}
static int fixtureMemcmp(const void* a, const void* b, size_t n) {
    return std::memcmp(a, b, n);
}

// The prim updaters: heap-allocated (the GC's destroy() does delete this).
// The GC calls s_primUpdater(node) once per destroyed node; a fresh
// heap-allocated updater (handle allocated, useCount 0 -> canDestroy) is
// returned so the GC's destroy() frees it. The observable GC behavior
// (PrimMap shrink + destroy lists + useCount reset) is what the test
// asserts; the updater free is the internal detail.
static al::ALUpdaterImp* fixturePrimUpdater(uintptr_t node) {
    (void)node;
    auto* imp = new al::ALUpdaterImp();
    al::ALUpdaterImp::allocate(imp);
    return imp;
}

int main() {
    // ── Layout: 120 bytes, original field offsets ──
    if (sizeof(DALPrimCommand) != 120)
        throw std::runtime_error("DALPrimCommand != 120 bytes");
    if (offsetof(DALPrimCommand, screen) != 0x00) throw std::runtime_error("screen @0x00");
    if (offsetof(DALPrimCommand, point) != 0x04) throw std::runtime_error("point @0x04");
    if (offsetof(DALPrimCommand, primType) != 0x14) throw std::runtime_error("primType @0x14");
    if (offsetof(DALPrimCommand, scale) != 0x18) throw std::runtime_error("scale @0x18");
    if (offsetof(DALPrimCommand, texPtr) != 0x20) throw std::runtime_error("texPtr @0x20");
    if (offsetof(DALPrimCommand, color) != 0x30) throw std::runtime_error("color @0x30");
    if (offsetof(DALPrimCommand, drawPriority) != 0x70) throw std::runtime_error("drawPriority @0x70");
    if (offsetof(DALPrimCommand, rotation) != 0x74) throw std::runtime_error("rotation @0x74");
    printf("[PASS] layout: 120 bytes, offsets match the original\n");

    // Bind the seams.
    df::s_hash = fixtureHash;
    df::s_memcmp = fixtureMemcmp;
    s_primUpdater = fixturePrimUpdater;

    // ── DALPrimAdd: append + count ──
    {
        clearPrimCommands();
        DALPrimCommand c{};
        c.screen = 0x1;
        c.primType = 0;
        c.drawPriority = 0.5f;
        c.rotation = 90;
        DALPrimAdd(c);
        DALPrimAdd(c);
        if (primCommandCount() != 2) throw std::runtime_error("primAdd: count");
        if (primCommandList()[0].drawPriority != 0.5f)
            throw std::runtime_error("primAdd: round-trip");
        clearPrimCommands();
        if (primCommandCount() != 0) throw std::runtime_error("primAdd: clear");
    }
    printf("[PASS] primadd: append + count + clear\n");

    // ── The GC: 1 entry, 3 nodes, useCount 1 -> 2 unused -> shrink to 1 ──
    {
        df::PrimMap().reset();
        df::UsePrimMap().reset();
        clearPrimCommands();
        primDestroyItemList().clear();
        primDestroyIdxList().clear();
        al::ALUpdaterImp::resetHandleManager();

        // The key (a single distinct prim key).
        df::PrimKey key{};
        key.screen = 0x10;
        key.scale[0] = 1.0f; key.scale[1] = 1.0f;
        key.primType = 0;
        key.point[0] = 1; key.point[4] = 5;

        // 3 nodes in PrimMap, 1 node + useCount 1 in UsePrimMap.
        df::poolInsert(df::PrimMap(), key, 0x11, 0);
        df::poolInsert(df::PrimMap(), key, 0x22, 0);
        df::poolInsert(df::PrimMap(), key, 0x33, 0);
        df::poolInsert(df::UsePrimMap(), key, 0x11, 1);

        if (df::PrimMap().size != 1) throw std::runtime_error("GC: PrimMap size");
        if (df::PrimMap().entryAt(0).nodes.size() != 3)
            throw std::runtime_error("GC: PrimMap node count");

        // DALPrimDrawStart: queue the unused nodes (indices 1, 2) + reset use.
        DALPrimDrawStart();
        if (primDestroyItemList().size() != 2)
            throw std::runtime_error("GC: should queue 2 unused nodes");
        if (primDestroyIdxList()[0] != 1 || primDestroyIdxList()[1] != 2)
            throw std::runtime_error("GC: wrong indices queued");
        if (df::UsePrimMap().entryAt(0).useCount != 0)
            throw std::runtime_error("GC: useCount should be reset to 0");

        // DALPrimExecCommand: apply the GC (empty command list, just the GC).
        DALPrimExecCommand();
        // The PrimMap entry shrinks to the used node count (1 node: n1).
        if (df::PrimMap().size != 1) throw std::runtime_error("GC: PrimMap size after");
        if (df::PrimMap().entryAt(0).nodes.size() != 1)
            throw std::runtime_error("GC: PrimMap should shrink to 1 node");
        if (df::PrimMap().entryAt(0).nodes[0] != 0x11)
            throw std::runtime_error("GC: the used node should survive");
        // (The 2 unused nodes' updaters are freed by the GC's destroy();
        // the observable shrink above is the assertion.)
        // The destroy lists are consumed.
        if (!primDestroyItemList().empty() || !primDestroyIdxList().empty())
            throw std::runtime_error("GC: destroy lists should be consumed");
    }
    printf("[PASS] gc: scan queues unused, apply shrinks + destroys\n");

    // ── The GC: nodeIdx 0 (last node) removes the whole entry ──
    {
        df::PrimMap().reset();
        df::UsePrimMap().reset();
        clearPrimCommands();
        primDestroyItemList().clear();
        primDestroyIdxList().clear();
        al::ALUpdaterImp::resetHandleManager();

        df::PrimKey key{};
        key.screen = 0x20;
        key.primType = 2;
        // 1 node in PrimMap, useCount 0 in UsePrimMap (fully unused).
        df::poolInsert(df::PrimMap(), key, 0x44, 0);
        df::poolInsert(df::UsePrimMap(), key, 0x44, 0);

        DALPrimDrawStart();
        if (primDestroyItemList().size() != 1)
            throw std::runtime_error("GC last: should queue 1");
        if (primDestroyIdxList()[0] != 0)
            throw std::runtime_error("GC last: index should be 0");
        DALPrimExecCommand();
        // The entry is removed entirely (nodeIdx 0 + useCount 0).
        if (df::PrimMap().size != 0) throw std::runtime_error("GC last: PrimMap should be empty");
        if (df::UsePrimMap().size != 0) throw std::runtime_error("GC last: UsePrimMap should be empty");
    }
    printf("[PASS] gc_last_node: whole entry removed\n");

    // Reset the seams.
    df::s_hash = nullptr;
    df::s_memcmp = nullptr;
    s_primUpdater = nullptr;
    al::ALUpdaterImp::resetHandleManager();

    printf("\nAll gfx_dal_prim tests passed.\n");
    return 0;
}
