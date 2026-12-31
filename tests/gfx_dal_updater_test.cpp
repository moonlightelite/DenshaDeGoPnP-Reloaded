// gfx_dal_updater_test.cpp — Tests for the updater command path
// (src/graphics/dal_updater.h + al_updater.h): the byte-exact DALUpdaterCommand
// (24 bytes 32-bit; 32 bytes in the 64-bit port with the two pointers widened),
// the ALUpdaterImp handle manager (allocate/resolve/invalidate — the
// generation-counter / sparse-array indirection), and the DALUpdaterAdd/
// ExecCommand consumer (the 4 cases: start / destroy / sleep / awake).
//
// The handle (the original's 32-bit ALHandle token, kept 32-bit here): low 16
// bits = the slot index, high 16 bits = the generation. Resolution validates
// the slot is in range + the stored generation matches + the slot's imp is
// live. Invalidation (on destroy) nulls the slot + bumps its generation, so
// every outstanding handle to it fails.

#include "../src/graphics/dal_updater.h"
#include "../src/graphics/al_updater.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>

using namespace dgf::gfx;

// The command's slot fields are uintptr_t (64-bit); wrap a pointer for them.
static inline uintptr_t P(uint32_t* p) { return reinterpret_cast<uintptr_t>(p); }

// The s_updaterSetup seam body (records the setup call).
static int g_setupCalls = 0;
static uint32_t g_setupArg = 0;
static void fixtureUpdaterSetup(al::ALUpdaterImp* imp, uint32_t arg) {
    (void)imp;
    g_setupCalls++;
    g_setupArg = arg;
}

// ── Layout: 32 bytes (64-bit) / 24 bytes (32-bit), original field offsets ──
static void test_layout() {
#ifdef __LP64__
    constexpr size_t kSize = 32, kInSlot = 0x08, kFunc = 0x10, kArg = 0x14, kPrio = 0x18, kOp = 0x1C;
#else
    constexpr size_t kSize = 24, kInSlot = 0x04, kFunc = 0x08, kArg = 0x0C, kPrio = 0x10, kOp = 0x14;
#endif
    if (sizeof(DALUpdaterCommand) != kSize)
        throw std::runtime_error("DALUpdaterCommand size mismatch");
    if (offsetof(DALUpdaterCommand, outSlot) != 0x00) throw std::runtime_error("outSlot @0x00");
    if (offsetof(DALUpdaterCommand, inSlot) != kInSlot) throw std::runtime_error("inSlot offset");
    if (offsetof(DALUpdaterCommand, updateFunc) != kFunc) throw std::runtime_error("updateFunc offset");
    if (offsetof(DALUpdaterCommand, arg) != kArg) throw std::runtime_error("arg offset");
    if (offsetof(DALUpdaterCommand, prio) != kPrio) throw std::runtime_error("prio offset");
    if (offsetof(DALUpdaterCommand, opcode) != kOp) throw std::runtime_error("opcode offset");
    printf("[PASS] layout: %zu bytes, offsets match the platform\n", kSize);
}

// ── The handle manager: allocate + resolve round-trips ──
static void test_handle_manager() {
    al::ALUpdaterImp::resetHandleManager();
    auto* imp = new al::ALUpdaterImp();
    const uint32_t h = al::ALUpdaterImp::allocate(imp);
    if (h == 0) throw std::runtime_error("allocate: handle should be nonzero");
    if (al::ALUpdaterImp::resolve(h) != imp)
        throw std::runtime_error("resolve: should return the allocated imp");
    // A fresh imp gets a distinct slot (a distinct handle).
    auto* imp2 = new al::ALUpdaterImp();
    const uint32_t h2 = al::ALUpdaterImp::allocate(imp2);
    if (h2 == h) throw std::runtime_error("allocate: handles should be distinct");
    if (al::ALUpdaterImp::resolve(h2) != imp2)
        throw std::runtime_error("resolve: second imp");
    // Invalidate h1 (simulate destroy): resolve(h1) now fails.
    al::ALUpdaterImp::invalidate(h);
    if (al::ALUpdaterImp::resolve(h) != nullptr)
        throw std::runtime_error("invalidate: stale handle should fail resolution");
    if (al::ALUpdaterImp::resolve(h2) != imp2)
        throw std::runtime_error("invalidate: other handles should survive");
    delete imp2;
    al::ALUpdaterImp::resetHandleManager();
    printf("[PASS] handle_manager: allocate/resolve/invalidate\n");
}

// ── Case 0 (start): allocates a new updater, writes the handle to *outSlot ──
static void test_case0_start() {
    clearUpdaterCommands();
    al::ALUpdaterImp::resetHandleManager();
    g_setupCalls = 0; g_setupArg = 0;
    s_updaterSetup = fixtureUpdaterSetup;

    uint32_t handle = 0;  // the handle storage (what outSlot points to)
    DALUpdaterCommand c{};
    c.outSlot = P(&handle);
    c.opcode = 0;
    c.updateFunc = 0x1234;
    c.arg = 0xAB;
    c.prio = 0.5f;
    DALUpdaterAdd(c);
    if (updaterCommandCount() != 1) throw std::runtime_error("case0: pre count");
    DALUpdaterExecCommand();
    if (handle == 0) throw std::runtime_error("case0: handle should be written");
    al::ALUpdaterImp* imp = al::ALUpdaterImp::resolve(handle);
    if (imp == nullptr) throw std::runtime_error("case0: handle should resolve");
    if (imp->updateFunc != (void*)0x1234) throw std::runtime_error("case0: updateFunc");
    if (imp->updatePrio != (int)(0.5f * 4096.0f)) throw std::runtime_error("case0: prio");
    if (g_setupCalls != 1) throw std::runtime_error("case0: setup should be called");
    if (g_setupArg != 0xAB) throw std::runtime_error("case0: setup arg");
    if (updaterCommandCount() != 0) throw std::runtime_error("case0: queue should clear");
    al::ALUpdaterImp::resetHandleManager();
    s_updaterSetup = nullptr;
    printf("[PASS] case0_start: handle written, func + prio + setup applied\n");
}

// ── Case 0 (start): a live old handle is destroyed first (useCount 0) ──
static void test_case0_destroy_old() {
    clearUpdaterCommands();
    al::ALUpdaterImp::resetHandleManager();
    // Create an old updater (live, useCount 0 -> destroyable).
    auto* oldImp = new al::ALUpdaterImp();
    const uint32_t oldHandle = al::ALUpdaterImp::allocate(oldImp);
    // Case 0 with outSlot holding the old handle: the old is destroyed + a new
    // one is allocated into the same slot.
    uint32_t handle = oldHandle;
    DALUpdaterCommand c{};
    c.outSlot = P(&handle);
    c.opcode = 0;
    c.prio = 0.0f;
    DALUpdaterAdd(c);
    DALUpdaterExecCommand();
    // The old handle is now stale (invalidated).
    if (al::ALUpdaterImp::resolve(oldHandle) != nullptr)
        throw std::runtime_error("case0: old handle should be invalidated");
    // The new handle is live + distinct.
    if (handle == oldHandle) throw std::runtime_error("case0: new handle should be distinct");
    if (al::ALUpdaterImp::resolve(handle) == nullptr)
        throw std::runtime_error("case0: new handle should resolve");
    al::ALUpdaterImp::resetHandleManager();
    printf("[PASS] case0_destroy_old: live old handle destroyed, new allocated\n");
}

// ── Case 1 (destroy): destroys the updater behind the handle ──
static void test_case1_destroy() {
    clearUpdaterCommands();
    al::ALUpdaterImp::resetHandleManager();
    auto* imp = new al::ALUpdaterImp();
    const uint32_t h = al::ALUpdaterImp::allocate(imp);
    uint32_t handle = h;
    DALUpdaterCommand c{};
    c.outSlot = P(&handle);
    c.opcode = 1;
    DALUpdaterAdd(c);
    DALUpdaterExecCommand();
    if (al::ALUpdaterImp::resolve(h) != nullptr)
        throw std::runtime_error("case1: handle should be destroyed (stale)");
    al::ALUpdaterImp::resetHandleManager();
    printf("[PASS] case1_destroy: updater behind the handle destroyed\n");
}

// ── Case 2 (sleep) / Case 3 (awake): toggle the sleep state ──
static void test_case2_3_sleep_awake() {
    clearUpdaterCommands();
    al::ALUpdaterImp::resetHandleManager();
    auto* imp = new al::ALUpdaterImp();
    const uint32_t h = al::ALUpdaterImp::allocate(imp);
    uint32_t handle = h;
    // Case 2: sleep.
    {
        DALUpdaterCommand c{};
        c.outSlot = P(&handle); c.opcode = 2;
        DALUpdaterAdd(c);
        DALUpdaterExecCommand();
        if (!imp->sleeping) throw std::runtime_error("case2: should be sleeping");
    }
    // Case 3: awake.
    {
        DALUpdaterCommand c{};
        c.outSlot = P(&handle); c.opcode = 3;
        DALUpdaterAdd(c);
        DALUpdaterExecCommand();
        if (imp->sleeping) throw std::runtime_error("case3: should be awake");
    }
    // Free the imp (it's still live).
    al::ALUpdaterImp::invalidate(h);
    delete imp;
    al::ALUpdaterImp::resetHandleManager();
    printf("[PASS] case2/3_sleep_awake: sleep state toggles\n");
}

int main() {
    test_layout();
    test_handle_manager();
    test_case0_start();
    test_case0_destroy_old();
    test_case1_destroy();
    test_case2_3_sleep_awake();
    printf("\nAll gfx_dal_updater tests passed.\n");
    return 0;
}
