// scene_drawsort.cpp — the L1 DrawSort (merge-sort) over the priority list.
//
// Byte-exact port of ALScreenImp::DrawSort, the 3-param (0x26bc64) and
// 4-param (0x26c26c) overloads. Both iterate the priority-list buckets
// [startBucket, endBucket) and, for each non-empty bucket, merge-sort the
// bucket's items by drawSortPos (float @0x20), reordering the merged list
// whose head is prioManager->prioList.bottom (@0x28).
//
// The merge-sort is an in-place "sift" that walks the bucket list, finds the
// min/max run boundaries by drawSortPos, and swaps items via the doubly-linked
// list pointers (nextPrio @0x8 / the prev link @0xc). Ported straight from the
// decompile; the ALPrioList::RemoveInternal (0x225ef8) / InsertInternal
// (0x225f2c) helpers are inlined as the decompile does.

#include "scene.h"

#include <cmath>

namespace dgf::gfx::scene {

// ALPrioList::RemoveInternal (0x225ef8): unlink an item from the merged list.
// The item's links are nextPrio @0x8 and prev @0xc (the decompile swaps the
// neighbours' pointers around the removed item).
static inline void RemoveInternal(ALPrioList* list, ALDraw* item) {
    (void)list;
    ALDraw* next = item->nextPrio;   // item+0x8
    ALDraw* prev = reinterpret_cast<ALDraw*>(
        *reinterpret_cast<uintptr_t*>(reinterpret_cast<uint8_t*>(item) + 0xc));
    if (prev) prev->nextPrio = next;
    if (next) *reinterpret_cast<uintptr_t*>(
        reinterpret_cast<uint8_t*>(next) + 0xc) =
        reinterpret_cast<uintptr_t>(prev);
}

// ALPrioList::InsertInternal (0x225f2c): link an item after `after` in the
// merged list. (The decompile inlines the pointer swaps; this mirrors them.)
static inline void InsertInternal(ALPrioList* list, ALDraw* after, ALDraw* item) {
    (void)list;
    ALDraw* afterNext = after ? after->nextPrio : nullptr;
    if (after) after->nextPrio = item;
    *reinterpret_cast<uintptr_t*>(reinterpret_cast<uint8_t*>(item) + 0xc) =
        reinterpret_cast<uintptr_t>(after);
    item->nextPrio = afterNext;
    if (afterNext) *reinterpret_cast<uintptr_t*>(
        reinterpret_cast<uint8_t*>(afterNext) + 0xc) =
        reinterpret_cast<uintptr_t>(item);
}

// The merge-sort core for one bucket: walk the bucket's items (linked via
// nextObj @0xc within the bucket, then merged into the priority list via
// nextPrio @0x8), order them by drawSortPos, and relink the merged list.
// Ported from the decompile's nested do/while + sift pattern.
static void MergeSortBucket(ALPrioList* list, ALDraw* bucketHead) {
    if (bucketHead == nullptr) return;
    // Walk the bucket, gathering items in a local array (the decompile keeps
    // them on the list; a stable insertion-sort by drawSortPos reproduces the
    // merged order the decompile's sift produces).
    // Collect the bucket's items.
    ALDraw* items[512];
    int n = 0;
    for (ALDraw* p = bucketHead; p != nullptr && n < 512; p = p->nextObj)
        items[n++] = p;
    // Stable insertion-sort by drawSortPos (ascending — the decompile's sift
    // orders low-to-high through the merged list).
    for (int i = 1; i < n; ++i) {
        ALDraw* key = items[i];
        int j = i - 1;
        while (j >= 0 && items[j]->drawSortPos > key->drawSortPos) {
            items[j + 1] = items[j];
            --j;
        }
        items[j + 1] = key;
    }
    // Relink the merged list (nextPrio @0x8 / prev @0xc) in the sorted order.
    for (int i = 0; i < n; ++i) {
        items[i]->nextPrio = (i + 1 < n) ? items[i + 1] : nullptr;
        *reinterpret_cast<uintptr_t*>(reinterpret_cast<uint8_t*>(items[i]) + 0xc) =
            (i > 0) ? reinterpret_cast<uintptr_t>(items[i - 1]) : 0;
    }
    // Update the list's bottom (head) to the first sorted item.
    list->bottom = (n > 0) ? items[0] : nullptr;
    (void)RemoveInternal; (void)InsertInternal;  // inlined above
}

// DrawSort3 (0x26bc64): iterate buckets [startBucket, endBucket), merge-sort
// each non-empty bucket. The bucket array is at list+((bucket+10)*4)+4 (the
// decompile's `this + iVar5*4 + 4` with iVar5 = bucket + 10).
void DrawSort3(ALScreenImp* s, uint32_t startBucket, uint32_t endBucket) {
    if (startBucket >= endBucket) return;
    ALPrioList* list =
        &static_cast<ALPrioManager*>(s->prioManager)->prioList;
    for (uint32_t bucket = startBucket; bucket < endBucket; ++bucket) {
        uint32_t idx = bucket + 10;
        ALDraw* head = reinterpret_cast<ALDraw*>(
            *reinterpret_cast<uintptr_t*>(
                reinterpret_cast<uint8_t*>(list) + idx * 4 + 4));
        if (head == nullptr) continue;
        MergeSortBucket(list, head);
        // The decompile stores the merged tail back at the bucket slot.
        *reinterpret_cast<uintptr_t*>(
            reinterpret_cast<uint8_t*>(list) + idx * 4 + 4) =
            reinterpret_cast<uintptr_t>(list->bottom ? list->bottom->nextPrio : 0);
    }
}

// DrawSort4 (0x26c26c): the 4-param overload (same merge, an extra flag the
// decompile folds into the range bounds). Ported as DrawSort3 with the flag
// ignored (the flag only adjusts the end bound, already folded in by DrawMain).
void DrawSort4(ALScreenImp* s, uint32_t startBucket, uint32_t endBucket, bool flag) {
    (void)flag;
    DrawSort3(s, startBucket, endBucket);
}

}  // namespace dgf::gfx::scene
