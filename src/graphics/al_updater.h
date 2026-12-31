// src/graphics/al_updater.h — ALUpdaterImp (the AL framework updater), the
// 64-bit re-implementation of the original's per-frame update object + its
// static handle manager.
//
// Source of truth: Ghidra program `dgf` — `DALUpdaterExecCommand` @ 0x19a08c
// (the consumer that drives every method here) and the ALUpdaterImp facts it
// confirms: the object is 72 bytes (operator_new(0x48)); its handle manager is
// a generation-counter / sparse-array indirection (handle low 16 bits = table
// index, high 16 bits = generation, validated against a per-slot stored
// generation before dereferencing); opcodes 0=start, 1=destroy, 2=sleep,
// 3=awake.
//
// THE HANDLE MANAGER (original HandleManager, 64-bit here): a sparse slot
// table. Each slot is {u16 gen, u16 pad, ALUpdaterImp*}. A handle packs
// (gen << 16) | idx. Resolution checks the slot is in range, the stored
// generation matches the handle's high 16, and the slot's imp is non-null.
// Allocation finds a free slot (or appends), assigns a fresh non-zero
// generation, and returns the packed handle. Invalidation (on destroy) nulls
// the slot's imp and bumps its generation, so every outstanding handle to it
// fails resolution.
//
// METHODS (the original's statics, re-abstracted 64-bit as members):
//   * setUpdateFunc(f)        — the original's ALUpdaterImp::SetUpdateFunc
//   * setUpdatePrio(p)        — the original's SetUpdatePrio (fixed-point int)
//   * sleep() / awake()       — the original's Sleep / Awake
//   * destroy()               — the original's Destroy (invalidate handle + free)
//   * getHandle()             — the original's GetHandle
//   * canDestroy()            — the destroy gate: the original only destroys
//                               when the owned node's use-count
//                               (*(*(imp+8)+0x38)+0x824) is 0; modelled as the
//                               updater's own useCount.
#pragma once

#include <cstdint>
#include <vector>

namespace dgf {
namespace gfx {
namespace al {

struct ALUpdaterImp {
    // ── State (the original's 72-byte object re-abstracted 64-bit) ──────
    uint32_t  handle = 0;            // the assigned handle (gen<<16 | idx)
    void*     updateFunc = nullptr;  // SetUpdateFunc (the per-frame callback)
    int       updatePrio = 0;        // SetUpdatePrio (fixed-point: prio*4096)
    bool      sleeping = false;      // Sleep / Awake state
    uint32_t  useCount = 0;          // the destroy gate (original *(data+0x38)+0x824)
    bool      destroyed = false;     // set by destroy()

    // ── The handle manager (original HandleManager: sparse + generations) ─
    struct Slot {
        uint16_t gen = 0;            // 0 = empty slot
        uint16_t pad = 0;
        ALUpdaterImp* imp = nullptr;
    };
    static std::vector<Slot>& slots() { static std::vector<Slot> s; return s; }
    static uint16_t& nextGen() { static uint16_t g = 1; return g; }

    // Assign a handle to `imp` (finds a free slot or appends). Returns the
    // packed handle. The caller owns `imp` (heap-allocated) until destroy().
    static uint32_t allocate(ALUpdaterImp* imp) {
        size_t idx = slots().size();
        for (size_t i = 0; i < slots().size(); ++i)
            if (slots()[i].imp == nullptr) { idx = i; break; }
        if (idx == slots().size()) slots().emplace_back();
        Slot& s = slots()[idx];
        s.gen = nextGen();
        if (nextGen() == 0xFFFF) nextGen() = 1; else nextGen()++;  // wrap, avoid 0
        s.imp = imp;
        imp->handle = ((uint32_t)s.gen << 16) | (uint32_t)idx;
        return imp->handle;
    }
    // Resolve a handle to its updater, or nullptr (bad index / stale
    // generation / freed slot).
    static ALUpdaterImp* resolve(uint32_t handle) {
        if (handle == 0) return nullptr;
        const uint32_t idx = handle & 0xFFFF;
        if (idx >= slots().size()) return nullptr;
        Slot& s = slots()[idx];
        if (s.gen != (handle >> 16)) return nullptr;  // generation mismatch
        return s.imp;
    }
    // Invalidate a handle (on destroy): null the slot's imp + bump its
    // generation so every outstanding handle to it fails.
    static void invalidate(uint32_t handle) {
        if (handle == 0) return;
        const uint32_t idx = handle & 0xFFFF;
        if (idx >= slots().size()) return;
        Slot& s = slots()[idx];
        s.imp = nullptr;
        if (s.gen == 0xFFFF) s.gen = 1; else s.gen++;
    }
    // Test/host seam: drop every slot (between test cases). NOT in the original.
    static void resetHandleManager() {
        slots().clear();
        nextGen() = 1;
    }

    // ── Methods ─────────────────────────────────────────────────────────
    void setUpdateFunc(void* f) { updateFunc = f; }
    void setUpdatePrio(int p) { updatePrio = p; }
    void sleep() { sleeping = true; }
    void awake() { sleeping = false; }
    uint32_t getHandle() const { return handle; }
    // The destroy gate (the original only destroys when the owned node's
    // use-count is 0).
    bool canDestroy() const { return useCount == 0; }
    // Destroy: invalidate the handle + free the object. The caller MUST gate
    // this on canDestroy() (the original's use-count check).
    void destroy() {
        invalidate(handle);
        destroyed = true;
        delete this;
    }
};

}  // namespace al
}  // namespace gfx
}  // namespace dgf
