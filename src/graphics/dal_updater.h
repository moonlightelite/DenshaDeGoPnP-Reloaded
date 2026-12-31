// src/graphics/dal_updater.h — DALUpdaterAdd + DALUpdaterExecCommand (the
// updater command queue + its consumer), the 64-bit re-implementation of the
// original's per-frame update-object command path.
//
// Source of truth: Ghidra program `dgf` — `DALUpdaterAdd` @ 0x19b680 (the
// `std::vector<DALUpdaterCommand>::emplace_back` append; the command is 24
// bytes = 0x18 in the original's 32-bit layout) and `DALUpdaterExecCommand` @
// 0x19a08c (the 4-case consumer). The consumer resolves handles through the
// static `ALUpdaterImp::HandleManager` (generation-counter / sparse-array
// indirection: handle low 16 bits = table index, high 16 bits = generation,
// validated against a per-slot stored generation before dereferencing) and
// drives ALUpdaterImp (72 bytes, operator_new(0x48)).
//
// 64-bit re-implementation: the command's pointer fields are widened to
// uintptr_t (the consumer dereferences them). The handle manager is the
// al::ALUpdaterImp (al_updater.h). The 4 cases:
//   0 = start:   (if *outSlot holds a live handle) destroy the old updater
//                (if its use-count is 0); allocate a new ALUpdaterImp, set the
//                update func + prio (if nonzero), and write its handle to
//                *outSlot.
//   1 = destroy: resolve the handle (*outSlot, or the inSlot node+4 when
//                outSlot is 0); destroy if the use-count is 0.
//   2 = sleep:   resolve the handle (*outSlot); Sleep.
//   3 = awake:   resolve the handle (*outSlot); Awake.
//
// THE DESTROY GATE: the original destroys only when the owned node's use-count
// (*(*(imp+8)+0x38)+0x824) is 0 — re-abstracted as the updater's own
// `useCount` field (the host sets it; the destroy is gated on canDestroy()).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "al_updater.h"

namespace dgf {
namespace gfx {

// ── The updater command (64-bit re-implementation of the original's 24-byte) ─
// Pointer fields widened to uintptr_t (the consumer dereferences them).
struct DALUpdaterCommand {
    uintptr_t outSlot;   // ptr to the uint32_t handle storage (0 => inSlot)
    uintptr_t inSlot;    // case 1 (outSlot==0): node pointer (+4 = imp)
    uint32_t  updateFunc; // case 0: the per-frame callback
    uint32_t  arg;        // case 0: the setup arg (vtable+0x40)
    float     prio;       // case 0: the update priority
    uint32_t  opcode;     // the case (0=start, 1=destroy, 2=sleep, 3=awake)
};

// ── The command queue (the original's UpdaterCommandList) ───────────────────
inline std::vector<DALUpdaterCommand>& updaterCommandList() {
    static std::vector<DALUpdaterCommand> l;
    return l;
}
inline void DALUpdaterAdd(const DALUpdaterCommand& cmd) { updaterCommandList().push_back(cmd); }
inline void clearUpdaterCommands() { updaterCommandList().clear(); }
inline size_t updaterCommandCount() { return updaterCommandList().size(); }

// The case-0 setup seam (the original's vtable+0x40 on the new updater's data
// sub-object, with the command's arg). The host binds; the test records.
inline void (*s_updaterSetup)(al::ALUpdaterImp* imp, uint32_t arg) = nullptr;

// ── DALUpdaterExecCommand (0x19a08c) — the byte-exact port ──────────────────
// Walks the command list in submission order, dispatching each case, then
// clears the list (the original's frame-boundary reset).
inline void DALUpdaterExecCommand() {
    auto& list = updaterCommandList();
    for (auto& c : list) {
        switch (c.opcode) {
        case 0: {
            // Destroy the old updater (if *outSlot holds a live handle).
            if (c.outSlot) {
                const uint32_t oldHandle = *(uint32_t*)c.outSlot;
                if (oldHandle != 0) {
                    if (al::ALUpdaterImp* imp = al::ALUpdaterImp::resolve(oldHandle)) {
                        if (imp->canDestroy()) imp->destroy();
                    }
                }
            }
            // Allocate a new updater (the original's operator_new(0x48) + ctor).
            al::ALUpdaterImp* imp = new al::ALUpdaterImp();
            if (c.updateFunc != 0)
                imp->setUpdateFunc(reinterpret_cast<void*>(
                    static_cast<uintptr_t>(c.updateFunc)));
            if (s_updaterSetup) s_updaterSetup(imp, c.arg);
            if (c.prio != 0.0f) imp->setUpdatePrio((int)(c.prio * 4096.0f));
            // Assign the handle + write it to *outSlot.
            const uint32_t handle = al::ALUpdaterImp::allocate(imp);
            if (c.outSlot) *(uint32_t*)c.outSlot = handle;
            break;
        }
        case 1: {
            al::ALUpdaterImp* imp = nullptr;
            if (c.outSlot == 0) {
                // The inSlot node+4 path (the original's *(inSlot+4)).
                if (c.inSlot) imp = *(al::ALUpdaterImp**)(c.inSlot + 4);
            } else {
                const uint32_t handle = *(uint32_t*)c.outSlot;
                if (handle != 0) imp = al::ALUpdaterImp::resolve(handle);
            }
            if (imp && imp->canDestroy()) imp->destroy();
            break;
        }
        case 2: {
            if (c.outSlot) {
                const uint32_t handle = *(uint32_t*)c.outSlot;
                if (handle != 0)
                    if (al::ALUpdaterImp* imp = al::ALUpdaterImp::resolve(handle)) imp->sleep();
            }
            break;
        }
        case 3: {
            if (c.outSlot) {
                const uint32_t handle = *(uint32_t*)c.outSlot;
                if (handle != 0)
                    if (al::ALUpdaterImp* imp = al::ALUpdaterImp::resolve(handle)) imp->awake();
            }
            break;
        }
        }
    }
    list.clear();  // the frame-boundary reset
}

}  // namespace gfx
}  // namespace dgf
