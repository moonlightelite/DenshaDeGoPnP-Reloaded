// src/graphics/release_al_texture.h — the byte-exact port of ReleaseALTexture
// (0x2141b9), the per-`_txm_dat` texture-release walk. Given a texture-data
// table it releases every texture head it lists: for each of the entryCount
// entries it resolves the head (from a pointer array or an inline head array,
// selected by packMode) and hands it to the per-head releaser (0x197fe8), which
// looks the head up in the global TextureMap, destroys the ALTexture, and erases
// the map entry.
//
// Source of truth: Ghidra program `dgf` — ReleaseALTexture @ 0x2141b9 (Thumb
// label; the disassembly lists the entry at 0x2141b8, 21 instructions, code
// 0x2141b8-0x2141e9). Raw disassembly (GROUND TRUTH) verified
// instruction-by-instruction:
//
//   002141b8: push {r3,r4,r5,lr}
//   002141ba: mov  r5, r0          r5 = param_1 (the _txm_dat*)
//   002141bc: ldr  r3, [r0,#0x18]  r3 = entryCount (+0x18)
//   002141be: cbz  r3, 0x2141e8    if (entryCount == 0) return
//   002141c0: movs r4, #0x0        r4 = 0        (entry index i)
// TOP:       002141c2
//   002141c2: cmp  r4, r3         compare i with entryCount
//   002141c4: mov.w r0, #0x0      r0 = 0        (head default = null)
//   002141c8: bcs  0x2141dc        if (i > entryCount) unsigned -> skip resolve
//   002141ca: ldr  r3, [r5,#0x14]  r3 = packMode (+0x14)
//   002141cc: cmp  r3, #0x1       compare packMode with 1
//   002141ce: itete eq
//   002141d0: ldr.eq  r3, [r5,#0x8]     if packMode==1: r3 = headPtrArray (+0x08)
//   002141d2: ldr.ne  r0, [r5,#0x10]    if packMode!=1: r0 = headArray (+0x10)
//   002141d4: ldr.eq.w r0, [r3,r4,lsl #2]  if ==1: head = headPtrArray[i]
//   002141d8: add.ne.w r0, r0, r4, lsl #4  if !=1: head = headArray + i*0x10
//   002141dc: bl   0x00197fe8      ReleaseALTextureHead(head)  [THE CALLEE]
//   002141e0: ldr  r3, [r5,#0x18]  r3 = entryCount (RELOADED)
//   002141e2: adds r4, #0x1        i++
//   002141e4: cmp  r3, r4
//   002141e6: bhi  0x2141c2        if (entryCount > i) unsigned -> TOP
//   002141e8: pop {r3,r4,r5,pc}
//
// NOTE: the decompiler mislabels the 0x2141dc callee as a recursive
// `ReleaseALTexture(TXM_HEAD*)`; the disassembly shows it is a DISTINCT
// function at 0x197fe8 (the per-head releaser). This function is NOT
// recursive — it is a flat loop.
//
// Decompiler (control flow identical once the callee is corrected):
//
//   void ReleaseALTexture(_txm_dat* t)
//   {
//     int32_t n = t->entryCount;
//     if (n != 0)
//       for (int32_t i = 0; ; i++) {
//         void* head = (i <= n) ?
//           (t->packMode == 1 ? t->headPtrArray[i]
//                             : t->headArray + i*0x10)
//                              : nullptr;
//         ReleaseALTextureHead(head);          // 0x197fe8
//         n = t->entryCount;                    // reloaded each pass
//         if (n <= i) break;
//       }
//   }
//
// ── The `_txm_dat` (re-implemented 64-bit; 32-bit offsets in comments) ──────
// The original is a 32-bit struct; this function touches exactly four fields
// (the 32-bit offsets are the audit trail):
//   +0x08  headPtrArray  ptr — array of head pointers (used when packMode==1)
//   +0x10  headArray     ptr — inline array of 0x10-byte heads (packMode!=1)
//   +0x14  packMode      int — 1: resolve heads via the pointer array; else
//                             resolve as an address into the inline head array
//   +0x18  entryCount    int — number of heads listed
// The 64-bit re-implementation keeps the same field ORDER with the natural
// 64-bit widths (the original's +0x00..+0x07 and +0x0c..+0x0f are other fields
// this function never touches; not modeled). The pointer stride is 8 bytes in
// the port (vs 4 in the 32-bit original) and the head-address arithmetic is
// 64-bit — the BEHAVIOUR (resolve the i-th head, one of two ways) is preserved.
// A fixed 8-byte pointer slot (the original's 32-bit pointer word, which is
// 8 bytes wide in the DAT layout regardless of the host pointer size).
union PtrSlot {
    void* value;
    uint64_t raw;
};
struct TxmDat {
    PtrSlot  headPtrArray;  // orig +0x08 — head-pointer array (packMode==1)
    PtrSlot  headArray;     // orig +0x10 — inline head array (packMode!=1)
    int32_t  packMode;      // orig +0x14
    int32_t  entryCount;    // orig +0x18
};
static_assert(sizeof(PtrSlot) == 8, "PtrSlot is a fixed 8-byte slot");
// (declared at dgf scope so the byte-exact test can build fixtures)

// ── Callee side-effects (verified against its disassembly) ──────────────────
//   ReleaseALTextureHead @ 0x197fe8: void ReleaseALTextureHead(TXM_HEAD* h) {
//     if (!h) return;
//     // look up h in the global TextureMap (std::map<TXM_HEAD*, ALTexture*>);
//     // if found: ALTexture* tex = map[h]; tex->vtable[2](tex)  [destroy];
//     //           erase map[h];
//   }
// The map-lookup + AL-destroy + erase is the callee's own work — carried by the
// seam (host: the real 0x197fe8; test: a recording fixture that logs the head
// argument). This port's own observable work is exactly: the per-entry head
// resolution (in the original's order) + the releaseHead call per entry.
//
// ── Porting conventions (matching free_car_event_tbl.h / map_free.h) ─────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The per-head releaser (0x197fe8) is a STATIC function: a SEAM — a bindable
//    function pointer. The host binds it to the real 0x197fe8; the byte-exact
//    test binds a recording fixture. An unbound seam is skipped.
//  * The `_txm_dat` is a PARAMETER (never a process-global), so it is passed
//    in directly (the native_ports.h forwarder calls impl_ReleaseALTexture(p)
//    as-is) — no global seam.
//
// ── UNBOUND in the host (not live release) ──────────────────────────────────
//  The stub dgf::ReleaseALTexture(void*) in native_ports.h:3174 is replaced by
//  a forwarder to impl_ReleaseALTexture at integration; the seam is bound there
//  (the real 0x197fe8). Until then the byte-exact test
//  (tests/release_al_texture_test.cpp) is the only consumer; it supplies a
//  recording fixture for the per-head releaser.
#pragma once

#include <cstdint>

namespace dgf {

namespace release_al_texture_detail {

// ── Function seam (original address, exact call shape) ──────────────────────
using ReleaseHeadFn = void (*)(void*);              // 0x197fe9 ReleaseALTextureHead(TXM_HEAD*)
inline ReleaseHeadFn s_releaseHead = nullptr;
inline void bindReleaseHead(ReleaseHeadFn f) { s_releaseHead = f; }

}  // namespace release_al_texture_detail

// ── ReleaseALTexture (0x2141b9) — the byte-exact port ───────────────────────
// The operations in the ORIGINAL's address order. One parameter: the _txm_dat*
// (the native_ports.h forwarder passes it through as-is). The original
// dereferences it directly (no null check), so the port does the same.
inline void impl_ReleaseALTexture(void* txm) {
    namespace d = release_al_texture_detail;
    const TxmDat* t = reinterpret_cast<const TxmDat*>(txm);

    // 002141bc: ldr r3,[r0,#0x18] — entryCount
    int32_t entryCount = t->entryCount;
    // 002141be: cbz r3 — if (entryCount == 0) return
    if (entryCount == 0) return;

    int32_t i = 0;
    for (;;) {
        // 002141c2/c4/c8: head = (i <= entryCount) ? resolve(i) : null
        void* head = nullptr;
        if (i <= entryCount) {
            // 002141ca/cc: packMode
            if (t->packMode == 1) {
                // 002141d0/d4: head = headPtrArray[i] (the i-th head pointer)
                head = static_cast<void* const*>(t->headPtrArray.value)[i];
            } else {
                // 002141d2/d8: head = headArray + i*0x10 (the i-th inline head)
                head = static_cast<uint8_t*>(t->headArray.value) + i * 0x10u;
            }
        }
        // 002141dc: bl 0x197fe8 — ReleaseALTextureHead(head)
        if (d::s_releaseHead) d::s_releaseHead(head);
        // 002141e0: reload entryCount (the original re-reads it each pass)
        entryCount = t->entryCount;
        // 002141e2: i++
        i++;
        // 002141e4/e6: bhi — loop while (entryCount > i)
        if (entryCount <= i) break;
    }
}

}  // namespace dgf
