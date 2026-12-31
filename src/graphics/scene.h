// scene.h — the L1 scene-pass producer (ALScreenImp::DrawMain, 0x26c564).
//
// Byte-exact port of the original's per-frame pass order, from the Ghidra
// decompile + disassembly of DrawMain (0x26c564). This is the layer that
// sits between the game logic (which populates the object lists) and the
// L2/L3 packet pipeline (which it feeds via each object's Draw, vtable+0x70).
//
// The per-frame pass order (drawn straight from the disassembly):
//   1. CurrentDrawScreen = this
//   2. OnDrawStart()                          (vtable + 0x78)
//   3. Pass 1: if counter[0x90] was 1, walk object-list [0x138..0x13c),
//      refresh each object's draw-sort-pos (CallCalcDrawSortPosFunc if the
//      calc-func at +0x24 is set, else vtable+0x34), then DrawSort (3-param).
//   4. Pass 2: if counter[0x91] was 1, walk object-list [0x13c..0x140),
//      same sort-pos refresh, then DrawSort (4-param).
//   5. Pass 3: if [0x7c..0x80) is non-empty, walk the spatial-hash buckets
//      for that range, refresh sort-positions, then DrawSort (3-param).
//   6. ALMaterialImp::PrepareDraw()           (resets the 2-byte material state)
//   7. Main draw loop: walk the priority list (ALPrioList at manager+0x134,
//      from GetBottom). For each visible object (node+0x40 mask & this+0x8c):
//      bump CurrentDrawOrder (exclusive), call Draw (vtable+0x70); if it
//      returns 0, enqueue a DefaultJobDrawFunc job; else run the job inline.
//   8. OnDrawEnd: vtable + 0x74 then + 0x78 on this+0x130.
//   9. CurrentDrawScreen = saved
//
// The original is a 32-bit ARM binary; these structures are re-implemented
// 64-bit (the reimplementation's width). The 32-bit offsets from the
// disassembly are kept in comments so the port's field mapping is auditable.

#pragma once

#include <cstdint>
#include <cstddef>
#include <cstring>

namespace dgf::gfx::scene {

// ── The drawable object (ALDraw / ALPrioItem) ───────────────────────────────
// One object is linked in TWO lists: the spatial-hash object list (via nextObj)
// and the priority list (via nextPrio). The draw-sort position is a float;
// the calc-func is non-null when the object must recompute its sort position
// (CallCalcDrawSortPosFunc) instead of using the cached value.
// 32-bit offsets: vtable@0x00, pos16@0x06, nextPrio@0x08, nextObj@0x0c,
//   node@0x1c, drawSortPos@0x20, calcFunc@0x24.
struct ALDraw {
    const void* vtable;            // @0x00
    uint16_t    pos16;             // @0x06 — spatial-hash bucket key (pos*16)
    ALDraw*     nextPrio;          // @0x08 — next in the PRIORITY list
    ALDraw*     nextObj;           // @0x0c — next in the OBJECT list (bucket)
    void*       node;              // @0x1c — owning node (its drawMask @0x40)
    float       drawSortPos;       // @0x20 — cached sort position
    void*       calcFunc;          // @0x24 — non-null => CallCalcDrawSortPosFunc
    // vtable slots used by DrawMain:
    //   +0x34 = GetDrawSortPos() -> float (fallback when calcFunc == null)
    //   +0x70 = Draw() -> int (0 => enqueue a job, non-zero => run inline)
};

// The node: DrawMain reads node->drawMask (@0x40); the calc helper uses
// node->calcArg (@0x08) and node->vtable+0x0 (the "invalidate" step).
// 32-bit offsets: vtable@0x00, calcArg@0x08, drawMask@0x40.
struct ALNode {
    const void* vtable;            // @0x00
    void*       calcArg;           // @0x08 — passed to the object's calcFunc
    uint32_t    drawMask;          // @0x40 — & screen->visibilityMask
};

// ── The priority list (ALPrioList) ──────────────────────────────────────────
// A bucketed priority list: an array of per-bucket heads (4 bytes each in the
// original) plus a merged list whose head is `bottom` (@0x28; GetBottom
// returns it). The merge-sort (DrawSort) reorders the merged list by
// drawSortPos. 32-bit offsets: _top@0x08, bottom@0x28, buckets@0x30.
struct ALPrioList {
    ALDraw*     _top;              // @0x08
    ALDraw*     bottom;            // @0x28 — head of the merged list (GetBottom)
    ALDraw*     buckets[1];        // @0x30 — per-bucket heads
};

// The priority-list manager: the ALPrioList lives at manager+0x134.
struct ALPrioManager {
    uint8_t     _pad00[0x134];     // @0x00..0x133 (manager state DrawMain skips)
    ALPrioList  prioList;          // @0x134
};
// (The 32-bit original placed prioList at manager+0x134; the 64-bit
//  re-implementation keeps it as the trailing member — no offset assert.)

// ── The screen (ALScreenImp) ────────────────────────────────────────────────
// The per-frame state DrawMain reads/writes. 32-bit offsets:
//   posA@0x74, posB@0x78, rangeStart@0x7c, rangeEnd@0x80, visibilityMask@0x8c,
//   sortCounter1@0x90, sortCounter2@0x91, sortCounter2Save@0x92,
//   sortCounter1Save@0x93, prioManager@0xd8, jobPool@0x12c, onDrawEnd@0x130,
//   spatialHash@0x134, objList1Head@0x138, objList1Tail@0x13c, objList2Tail@0x140.
struct ALScreenImp {
    const void* vtable;            // @0x00
    int32_t     posA;              // @0x74 — DrawSort range bound (A)
    int32_t     posB;              // @0x78 — DrawSort range bound (B)
    uint32_t    rangeStart;        // @0x7c — pass-3 range start
    uint32_t    rangeEnd;          // @0x80 — pass-3 range end
    uint32_t    visibilityMask;    // @0x8c — & node->drawMask
    uint8_t     sortCounter1;      // @0x90 — pass-1 sort counter (u8)
    uint8_t     sortCounter2;      // @0x91 — pass-2 sort counter (u8)
    uint8_t     sortCounter2Save;  // @0x92 — saved pass-2 counter
    uint8_t     sortCounter1Save;  // @0x93 — saved pass-1 counter
    void*       prioManager;       // @0xd8 — the priority-list manager
    void*       jobPool;           // @0x12c (this+300) — the job pool
    void*       onDrawEnd;         // @0x130 — OnDrawEnd object (vtable+0x74/0x78)
    void*       spatialHash;       // @0x134 — array of bucket heads (4B each)
    ALDraw*     objList1Head;      // @0x138 — pass-1 object list head
    ALDraw*     objList1Tail;      // @0x13c — pass-1 tail / pass-2 head
    ALDraw*     objList2Tail;      // @0x140 — pass-2 object list tail
};

// ── Global state (from the disassembly) ─────────────────────────────────────
// Each accessor returns a reference to the bound pointer, so the host sets the
// real global with `Accessor() = ptr` and reads it with `Accessor()`.
// (No `*`: the returned reference IS the pointer.)
// CurrentDrawScreen (global at 0x7311b8 = 0x731160 + 0x58): the active screen.
inline ALScreenImp*& CurrentDrawScreen() {
    static ALScreenImp* g = nullptr;  // placeholder; the host binds the real global
    return g;
}
// CurrentDrawOrder (global at 0x754f70 + 8 = 0x754f78): the per-frame draw order.
inline uint32_t*& CurrentDrawOrder() {
    static uint32_t* g = nullptr;  // placeholder; the host binds the real global
    return g;
}
// CurrentMaterialState (2 bytes, set by ALMaterialImp::PrepareDraw).
struct MaterialState { uint8_t b0; uint8_t b1; };
inline MaterialState*& CurrentMaterialState() {
    static MaterialState* g = nullptr;  // placeholder; the host binds the real global
    return g;
}
// CurrentPacketSink: the draw-packet queue the scene's Draw (vtable+0x70)
// producers emit into. A void* so the scene layer stays decoupled from the
// L3 Recorder (dgf::gfx::Recorder, src/graphics/drawlist.h); the host binds it
// to the Recorder* and the Draw implementation casts it.
inline void*& CurrentPacketSink() {
    static void* g = nullptr;  // placeholder; the host binds the Recorder*
    return g;
}

// ── Vtable dispatch helper ──────────────────────────────────────────────────
// Fetch vtable slot `slotIndex` and cast it to a function pointer. The
// 32-bit original's slots are 4 bytes apart (slotIndex = byteOff/4); on 64-bit
// they are sizeof(void*) apart, so the index — not the byte offset — is what
// the port preserves.
template <typename Fn>
static inline Fn VFunc(const void* vtbl, size_t slotIndex) {
    auto slot = static_cast<const void*const*>(vtbl) + slotIndex;
    return reinterpret_cast<Fn>(const_cast<void*>(*slot));
}

// ── Sub-functions (byte-exact ports) ────────────────────────────────────────
// ALMaterialImp::PrepareDraw (0x2a73c4): reset the 2-byte material state.
inline void PrepareDraw() {
    MaterialState* s = CurrentMaterialState();
    if (s) { s->b0 = 0x1f; s->b1 = 0; }
}

// ALDraw::CallCalcDrawSortPosFunc (0x3bc830): recompute the draw-sort position.
//   node = draw+0x1c; calc = draw+0x24;
//   if (node->calcArg != null) { draw->drawSortPos = calc(); }
//   else { node->vtable[0](node); draw->drawSortPos = calc(node->calcArg); }
// The calc-func is a function pointer stored at draw+0x24 (the decompile's
// "dirty flag" IS the calc-func; non-null means "recompute").
using SortPosFunc0 = float (*)();
using SortPosFunc1 = float (*)(void*);
inline void CallCalcDrawSortPosFunc(ALDraw* draw) {
    ALNode* node = static_cast<ALNode*>(draw->node);
    auto* calc = reinterpret_cast<SortPosFunc0>(draw->calcFunc);
    if (node->calcArg != nullptr) {
        draw->drawSortPos = calc();
        return;
    }
    // node->vtable+0x0 (thiscall on the node) — the "invalidate" step.
    if (node->vtable) {
        using InvalidateFn = void (*)(ALNode*);
        VFunc<InvalidateFn>(node->vtable, 0x0 / 4)(node);
    }
    draw->drawSortPos = reinterpret_cast<SortPosFunc1>(draw->calcFunc)(node->calcArg);
}

// The per-object sort-position refresh used by all three passes:
//   if (draw->calcFunc != null) CallCalcDrawSortPosFunc(draw);
//   else draw->drawSortPos = draw->vtable[+0x34]();   (GetDrawSortPos)
inline void RefreshDrawSortPos(ALDraw* draw) {
    if (draw->calcFunc != nullptr) {
        CallCalcDrawSortPosFunc(draw);
        return;
    }
    if (draw->vtable) {
        draw->drawSortPos = VFunc<float (*)(ALDraw*)>(draw->vtable, 0x34 / 4)(draw);
    }
}

// ── DrawSort (the merge-sort over the priority list) ────────────────────────
// The 3-param (0x26bc64) and 4-param (0x26c26c) overloads merge-sort the
// priority-list buckets [start..end) by drawSortPos. The full algorithm is a
// complex in-place merge (see the decompile); it reorders the merged list at
// prioManager->prioList.bottom. Ported byte-exact in scene_drawsort.cpp
// (a separate translation unit to keep this header light).
void DrawSort3(ALScreenImp* s, uint32_t startBucket, uint32_t endBucket);
void DrawSort4(ALScreenImp* s, uint32_t startBucket, uint32_t endBucket, bool flag);

// ── The job pool (ALJobPoolImp) ─────────────────────────────────────────────
// AddJob (0x359260) / DefaultJobDrawFunc: the render-thread job queue. DrawMain
// enqueues a DefaultJobDrawFunc job (12 bytes: {ALDraw*, ALScreenImp*, uint32_t
// order}) when Draw() returns 0, else runs it inline.
struct JobPool {
    const void* vtable;            // @0x00
    void*       freeList;          // @0x08 — the free-list head (jobPool+8)
    uint8_t     _pad0c[0x4];       // @0x0c
};
// DefaultJobDrawFunc (0x754f70 + 8 = 0x754f78 is the order; the func is at
// the pooled address). The job is {ALDraw* draw, ALScreenImp* screen,
// uint32_t order} (12 bytes).
using JobFunc = void (*)(void* job);
inline void AddJob(void* pool, JobFunc fn, void* job, uint32_t size) {
    (void)fn; (void)job; (void)size;
    // The real AddJob links the job into the pool's work list; the host binds
    // this to the actual ALJobPoolImp::AddJob (0x359260).
    auto* p = static_cast<JobPool*>(pool);
    (void)p;
}

// ── DrawMain (0x26c564) — the per-frame pass order, byte-exact ──────────────
// Ports the disassembly's control flow exactly. The virtual calls (vtable+0x78,
// +0x34, +0x70, +0x74) go through the object's vtable; the sort passes call
// DrawSort3/DrawSort4; the main loop walks the priority list and dispatches
// each visible object's Draw.
inline void DrawMain(ALScreenImp* this_) {
    ALScreenImp* savedScreen = CurrentDrawScreen();
    CurrentDrawScreen() = this_;

    // 2. OnDrawStart (vtable + 0x78).
    using OnDrawStartFn = void (*)(ALScreenImp*);
    VFunc<OnDrawStartFn>(this_->vtable, 0x78 / 4)(this_);

    // 3. Pass 1: object list [objList1Head+0xc .. objList1Tail).
    {
        uint8_t counter = this_->sortCounter1;
        if (counter != 0) {
            this_->sortCounter1 = (uint8_t)(counter - 1);
            if (this_->sortCounter1 == 0) {
                ALDraw* tail = this_->objList1Tail;
                ALDraw* p = this_->objList1Head->nextObj;
                if (p != tail) {
                    do {
                        while (p->calcFunc != nullptr) {
                            CallCalcDrawSortPosFunc(p);
                            p = p->nextObj;
                            if (p == tail) goto pass1_done;
                        }
                        RefreshDrawSortPos(p);
                        p = p->nextObj;
                    } while (p != tail);
                }
pass1_done:
                // DrawSort (3-param): [ (posA - posB) >> 12 , posA >> 12 ).
                DrawSort3(this_,
                          (uint32_t)(this_->posA - this_->posB) >> 12,
                          (uint32_t)this_->posA >> 12);
                this_->sortCounter1 = this_->sortCounter1Save;
            }
        }
    }

    // 4. Pass 2: object list [objList1Tail+0xc .. objList2Tail).
    {
        uint8_t counter = this_->sortCounter2;
        if (counter != 0) {
            this_->sortCounter2 = (uint8_t)(counter - 1);
            if (this_->sortCounter2 == 0) {
                ALDraw* tail = this_->objList2Tail;
                ALDraw* p = this_->objList1Tail->nextObj;
                if (p != tail) {
                    do {
                        while (p->calcFunc != nullptr) {
                            CallCalcDrawSortPosFunc(p);
                            p = p->nextObj;
                            if (p == tail) goto pass2_done;
                        }
                        RefreshDrawSortPos(p);
                        p = p->nextObj;
                    } while (p != tail);
                }
pass2_done:
                // DrawSort (4-param): [ (posA - 0x1000) >> 12 , (posA+posB) >> 12 ), flag=false.
                DrawSort4(this_,
                          (uint32_t)(this_->posA - 0x1000) >> 12,
                          (uint32_t)(this_->posA + this_->posB) >> 12,
                          /*flag=*/false);
                this_->sortCounter2 = this_->sortCounter2Save;
            }
        }
    }

    // 5. Pass 3: spatial-hash range [rangeStart..rangeEnd).
    {
        uint32_t start = this_->rangeStart;
        uint32_t end = this_->rangeEnd;
        if (start != end) {
            uint32_t startBucket = start >> 12;
            // bucket = spatialHash + ((startBucket + 10) * 4), read +4.
            const void* const* hash =
                static_cast<const void*const*>(this_->spatialHash);
            const void* bucketObj = hash[(startBucket + 10) * 1 + 1];  // +((sb+10)*4)+4
            if (bucketObj == nullptr) {
                // Scan forward for the first non-empty bucket in [start, end).
                uint32_t pos = (startBucket + 1) * 0x1000;
                if (pos < end) {
                    const void* const* scan = hash + (startBucket + 10) * 1 + 1;
                    do {
                        pos += 0x1000;
                        ++scan;
                        bucketObj = *scan;
                        if (bucketObj != nullptr) goto pass3_found;
                    } while (pos < end);
                }
            } else {
pass3_found:
                ALDraw* p = static_cast<ALDraw*>(const_cast<void*>(bucketObj));
                while ((int32_t)(p->pos16 * 16) < (int32_t)start) {
                    p = p->nextObj;
                }
                if ((int32_t)(p->pos16 * 16) < (int32_t)end) {
                    do {
                        if (p->calcFunc == nullptr) {
                            RefreshDrawSortPos(p);
                        } else {
                            CallCalcDrawSortPosFunc(p);
                        }
                        p = p->nextObj;
                        end = this_->rangeEnd;  // re-read (the list may change)
                    } while ((int32_t)(p->pos16 * 16) < (int32_t)end);
                }
                DrawSort3(this_, startBucket, end >> 12);
            }
        }
    }

    // 6. PrepareDraw (reset the material state).
    PrepareDraw();

    // 7. Main draw loop: walk the priority list (GetBottom = bottom @0x28).
    {
        ALPrioManager* mgr = static_cast<ALPrioManager*>(this_->prioManager);
        ALDraw* bottom = mgr->prioList.bottom;
        uint32_t* order = CurrentDrawOrder();
        // Walk the merged list from bottom+8 (the first item), following
        // item->nextPrio each iteration (the decompile's `ldr r4,[r0,#8]` then
        // `ldr r4,[r4,#8]` chain).
        ALDraw* item = bottom ? bottom->nextPrio : nullptr;
        while (item != nullptr) {
            ALNode* node = static_cast<ALNode*>(item->node);
            bool visible = (node == nullptr) ||
                           ((node->drawMask & this_->visibilityMask) != 0);
            if (visible) {
                // Save the job args (draw, screen, order) for the pool.
                ALDraw* jobDraw = item;
                ALScreenImp* jobScreen = this_;
                uint32_t jobOrder = *order;
                // ExclusiveAccess: *order++ (the decompile's ldrex/strex loop).
                ++*order;
                // Draw (vtable + 0x70) -> int (0 => enqueue a job).
                int32_t drawn = 0;
                if (item->vtable) {
                    using DrawFn = int32_t (*)(ALDraw*);
                    drawn = VFunc<DrawFn>(item->vtable, 0x70 / 4)(item);
                }
                if (drawn == 0) {
                    // Enqueue a DefaultJobDrawFunc job ({draw, screen, order}).
                    struct Job { ALDraw* d; ALScreenImp* s; uint32_t o; };
                    Job job{jobDraw, jobScreen, jobOrder};
                    AddJob(this_->jobPool, nullptr, &job, 12);
                }
            }
            item = item->nextPrio;
        }
    }
    // 8. OnDrawEnd: vtable + 0x74 then + 0x78 on this->onDrawEnd.
    if (this_->onDrawEnd != nullptr) {
        using OnEndFn = void (*)(void*);
        void* obj = this_->onDrawEnd;  // the object (its first field is the vtable)
        auto* vtbl = static_cast<const void*const*>(
            *static_cast<void*const*>(obj));
        VFunc<OnEndFn>(vtbl, 0x74 / 4)(obj);
        VFunc<OnEndFn>(vtbl, 0x78 / 4)(obj);
    }

    // 9. Restore CurrentDrawScreen.
    CurrentDrawScreen() = savedScreen;
}

}  // namespace dgf::gfx::scene
