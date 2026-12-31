// gfx_dal_init_test.cpp — Tests for DALInit (src/graphics/al_system.h): the
// byte-exact system bootstrap. DALInit sets the ALSystemImp::BeforeHierarchyCalc
// func static to a live dispatcher (non-null) and the data static to 0. The
// dispatcher drains the DAL command queues in the original's order.
//
// This test links the dispatcher by including the dal_*.h headers it drains,
// so it also proves the full frame-loop hook (DALInit -> the static -> the
// consumer dispatch) is wired end-to-end.

#include "../src/graphics/al_system.h"
#include "../src/graphics/dal_updater.h"
#include "../src/graphics/dal_prim.h"
#include "../src/graphics/dal_screen.h"
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;
namespace df = ::dgf::gfx::drawfamily;

// The hash + memcmp seams (bound so the dispatcher's DALPrimDraw works).
static uint32_t fixtureHash(const uint8_t* p, size_t n) {
    uint32_t h = 0x811C9DC5u;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 0x01000193u; }
    return h;
}
static int fixtureMemcmp(const void* a, const void* b, size_t n) {
    return std::memcmp(a, b, n);
}

// The s_createPrim seam (DALPrimDraw needs it for a new entry).
static uintptr_t fixtureCreatePrim() {
    static uintptr_t n = 0x1000;
    return n++;
}

// ── DALInit: the two statics are set to the byte-exact values ──
static void test_init_sets_statics() {
    // Reset to a known state first.
    al::ALSystemImp::beforeHierarchyCalcFunc() = nullptr;
    al::ALSystemImp::beforeHierarchyCalcData() = (void*)0xDEAD;
    DALInit();
    if (al::ALSystemImp::beforeHierarchyCalcFunc() == nullptr)
        throw std::runtime_error("BeforeHierarchyCalcFunc should be non-null after DALInit");
    if (al::ALSystemImp::beforeHierarchyCalcData() != nullptr)
        throw std::runtime_error("BeforeHierarchyCalcData should be null (0) after DALInit");
    printf("[PASS] init_sets_statics: func non-null, data null\n");
}

// ── DALInit: idempotent (calling twice keeps the statics valid) ──
static void test_init_idempotent() {
    DALInit();
    const auto f1 = al::ALSystemImp::beforeHierarchyCalcFunc();
    const auto d1 = al::ALSystemImp::beforeHierarchyCalcData();
    DALInit();
    if (al::ALSystemImp::beforeHierarchyCalcFunc() != f1)
        throw std::runtime_error("func static should be stable across DALInit");
    if (al::ALSystemImp::beforeHierarchyCalcData() != d1)
        throw std::runtime_error("data static should be stable across DALInit");
    printf("[PASS] init_idempotent: statics stable\n");
}

// ── The dispatcher: drains the updater + prim + screen command queues ──
static void test_dispatcher_drains_queues() {
    // Seed one command in each of the three drained queues.
    clearUpdaterCommands();
    clearPrimCommands();
    clearScreenCommands();

    uint32_t handle = 0;  // the updater handle storage (case 0 writes it)
    DALUpdaterCommand uc{};
    uc.outSlot = reinterpret_cast<uintptr_t>(&handle);
    uc.opcode = 1;  // destroy (a no-op with no live handle)
    DALUpdaterAdd(uc);

    DALPrimCommand pc{};
    // The prim dispatch is a no-op here (s_createPrim + the setup seams are
    // unbound -> node 0, no setup); only the queue drain is asserted.
    DALPrimAdd(pc);

    DALScreenCommand sc{};
    sc.opcode = 7;  // node off (ALDMapScreen is null -> a no-op)
    DALScreenAdd(sc);

    if (updaterCommandCount() != 1) throw std::runtime_error("pre-dispatch updater count");
    if (primCommandCount() != 1) throw std::runtime_error("pre-dispatch prim count");
    if (screenCommandCount() != 1) throw std::runtime_error("pre-dispatch screen count");

    // Bind the seams the dispatcher's DALPrimDraw needs.
    df::s_hash = fixtureHash;
    df::s_memcmp = fixtureMemcmp;
    df::s_createPrim = fixtureCreatePrim;
    // Invoke the installed dispatcher (the frame-boundary drain).
    al::ALSystemImp::beforeHierarchyCalcFunc()();
    df::s_hash = nullptr;
    df::s_memcmp = nullptr;
    df::s_createPrim = nullptr;
    // All three queues should be drained (the frame-boundary reset).
    if (updaterCommandCount() != 0) throw std::runtime_error("post-dispatch updater count");
    if (primCommandCount() != 0) throw std::runtime_error("post-dispatch prim count");
    if (screenCommandCount() != 0) throw std::runtime_error("post-dispatch screen count");
    printf("[PASS] dispatcher_drains_queues: updater+prim+screen all drained\n");
}

int main() {
    test_init_sets_statics();
    test_init_idempotent();
    test_dispatcher_drains_queues();
    printf("\nAll gfx_dal_init tests passed.\n");
    return 0;
}
