// src/graphics/set_train_obj_link.h - the byte-exact port of
// __settrainobjlink (0x1b2478), the per-car train object linker.
//
// The caller (procTrainModel) drives __settrainobjlink(&trainsys, &trainobj,
// carIndex, r7) once per train, in the model-load pass, before the per-car
// procObjectAll. For each car it walks the train's per-car record table and
// links each car's objctl (the per-car render object) to its PDB model chain,
// stamping the objctl's three render fields (objId at 0x11c, the type tag at
// 0x124, and the render-mode/seed word at 0x120).
//
// It has three link paths, chosen by the per-car record's flag word (rec[1]):
//   * Path A (bit 17 of the flags, 0x20000): the MAIN bank. r7 (the asset
//     index) is refreshed from the record idx (rec[3]); the objId is
//     A[0x14] + r7; the render-mode word is stamped 0xba83126f (= -0.001f,
//     stored RAW, not as a float). Guarded by recTable[0x10] (bank0) != 0.
//   * Path B (bits 18-23 set, bit 17 clear): the VARIANT banks. r7 is the
//     caller's AMBIENT (stale) value, NOT refreshed. The sub-bank and the
//     offset are chosen by the exact ARM test `lsls r2, flags, #13; bpl`:
//     - (flags << 13) > 0  (block 13): X = recTable[0x10] + r7 +
//       recTable[0x14] + A_word[C + 0x2d]; guarded by recTable[0x18] != 0.
//     - (flags << 13) <= 0 (block 14): X = recTable[0x10] + r7 + A[0x18];
//       guarded by recTable[0x14] != 0.
//     Both stamp the render-mode word 0xba83126f.
//   * Path C (no bits 17-23 set): the NORMAL link. No refresh; objId =
//     idx + carSlot*32 + A[0x2a8]; the type tag is 3 (not 2) and the
//     render-mode word is 0. If the record's typeTag (rec[0]) == 4, the car
//     is a "skip" type: no full store, just advance the count.
//
// After each record (or the skip) the count advances by 1 and the loop
// terminates when count >= (carFlags - 2), UNSIGNED, where carFlags =
// B[0x44]. (The original returns carFlags; the port is void - the caller
// ignores the return value.)
//
//   _trainsys* A = arg1 (r9): the game object / trainsys base.
//   _trainobj* B = arg2 (r5): the train object (the per-train state).
//   int  C       = arg3 (r2): the car index (used to address A's per-car
//                             table at word C + 0x2c).
//   r7           = the caller's ambient r7 (the "stale assetIndex"). Path A
//                  refreshes it from the record idx; paths B/C leave it.
//
// Fields read/written (u32 word offsets):
//   A[0x14/4] = A[5]; A[0x18/4] = A[6]; A[0x2a8/4] = A[0x6d] (objectIdBase);
//   A_word[C + 0x2d] (the r11+4 read, only on the block-13 path).
//   B[0] = objctl base (the per-car objctl array, word 0); B[0x3c/4] =
//   B[0xf] = pdb; B[0x40/4] = B[0x10] = recTable; B[0x44/4] = B[0x11] =
//   carFlags (the loop bound).
//   recTable[2] = carSlot; recTable[4] = bank0 (0x10); recTable[5] (0x14);
//   recTable[6] (0x18); recTable[0x2c] (0xb0) = recBase (word index of the
//   per-car record array; each record is 4 u32 words).
//   rec[i] = recBase[u*4 + i]: rec[0]=typeTag, rec[1]=flags, rec[3]=idx.
//   obj = base[u + 2]; writes obj[0x11c/4] (objId), obj[0x120/4] (mode/seed),
//   obj[0x124/4] (type tag).
//
// Source of truth: Ghidra program `dgf` - __settrainobjlink @ 0x1b2478 (Thumb-2,
// 106 instructions per Ghidra's function metrics, 17 basic blocks, 290 bytes
// 0x1b2478..0x1b2599, 2 calls: 1 to objLinkPdb). Raw disassembly (GROUND
// TRUTH), verified instruction-by-instruction. NOTE: the disassembler's text
// display lumps the 2-byte `it eq`-conditional `ldr r0,[r5,#0x44]` at
// 0x1b2548 onto the `it eq` line - it is a real 106th instruction (see the
// decompiler's `0x1b2548 result = *(arg2 + 0x44)`); it is why the tail bound
// is always carFlags.

//   001b2478: push  {r3, r4, r5, r6, r7, r8, r9, r10, r11, lr}
//   001b247c: mov   r9, r0
//   001b247e: ldr   r0, [r1, #0x44]          ; r0 = carFlags = B[0x44]
//   001b2480: mov   r5, r1                   ; r5 = B
//   001b2482: cmp   r0, #2
//   001b2484: beq   #0x1b2596                ; carFlags == 2 -> return
//   001b2488: add   r11, r2, #0x2c           ; r11 = C + 0x2c
//   001b248c: movw  r8, #0x126f
//   001b2490: movs  r2, #0                   ; r2 = u = 0
//   001b2492: ldr   r3, [r1, #0x40]          ; r3 = recTable = B[0x40]
//   001b2494: add   r11, r9, r11, lsl #2     ; r11 = A + 4*(C + 0x2c)
//   001b2498: movt  r8, #0xba83              ; r8 = 0xba83126f (-0.001f)
//   001b249c: mov   r4, r2                   ; r4 = count = 0
//   001b249e: b     #0x1b24e6                ; -> loop head
//   ── loop head ──
//   001b24e6: ldr   r1, [r3, #0xb0]          ; r1 = recBase = recTable[0xb0]
//   001b24ea: lsl   r10, r2, #4              ; r10 = u*16 (bytes) = u*4 (words)
//   001b24ee: add   r1, r1, r10              ; r1 = &rec = recBase + u*4
//   001b24f0: ldr   r6, [r1, #4]             ; r6 = rec[1] = flags
//   001b24f2: tst   r6, #0xe0000
//   001b24f6: beq   #0x1b2522                ; (flags & 0xe0000) == 0 -> path C
//   001b24f8: tst   r6, #0x20000
//   001b24fc: add   r2, r2, #2               ; u2 = u + 2 (both A and B)
//   001b2500: bne   #0x1b24a0                ; (flags & 0x20000) != 0 -> path A
//   ── path A (0x1b24a0) ──
//   001b24a0: ldr   r7, [r1, #0xc]           ; r7 = rec[3] (refresh)
//   001b24a2: ldr   r6, [r3, #0x10]          ; r6 = bank0 = recTable[0x10]
//   001b24a4: ldr   r1, [r5]                 ; r1 = base = B[0]
//   001b24a6: ldr   r10, [r1, r2, lsl #2]    ; r10 = base[u+2] = obj
//   001b24aa: ldr   r1, [r5, #0x3c]          ; r1 = pdb = B[0x3c]
//   001b24ac: cbz   r6, #0x1b24dc            ; bank0 == 0 -> tail (skip link)
//   001b24ae: ldr   r6, [r9, #0x14]          ; r6 = A[0x14]
//   001b24b2: add   r6, r7                   ; r6 = X = A[0x14] + r7
//   001b24b4: mov   r2, r6                   ; r2 = X (call arg3)
//   001b24b6: mov   r0, r10                  ; r0 = obj (call arg1)
//   001b24b8: bl    #0x200fc4                ; objLinkPdb(obj, pdb, X)
//   001b24bc: ldr   r3, [r5, #0x40]          ; r3 = recTable (reload)
//   001b24be: movs  r0, #2
//   001b24c0: ldr   r2, [r9, #0x2a8]         ; r2 = A[0x2a8] = objectIdBase
//   001b24c4: ldr   r1, [r3, #8]             ; r1 = recTable[2] = carSlot
//   001b24c6: str   r0, [r10, #0x124]        ; obj[0x124] = 2
//   001b24ca: str   r8, [r10, #0x120]        ; obj[0x120] = 0xba83126f
//   001b24ce: ldr   r0, [r5, #0x44]          ; r0 = carFlags
//   001b24d0: add   r6, r6, r1, lsl #5       ; r6 = X + carSlot*32 (r1 = carSlot)
//   001b24d4: add   r6, r2, r6, lsl #1
//   001b24d8: str   r6, [r10, #0x11c]        ; obj[0x11c] = objId
//   ── tail (0x1b24dc) ──
//   001b24dc: adds  r4, #1                   ; count++
//   001b24de: subs  r1, r0, #2               ; r1 = carFlags - 2
//   001b24e0: cmp   r4, r1
//   001b24e2: mov   r2, r4                   ; u = count
//   001b24e4: bcs   #0x1b257c                ; count >= (carFlags - 2) -> return
//   ── path B (0x1b2502): (flags & 0xe0000) != 0, bit 17 clear ──
//   001b2502: ldr   lr, [r5]                 ; lr = base = B[0]
//   001b2506: ldr   r1, [r5, #0x3c]          ; r1 = pdb = B[0x3c]
//   001b2508: ldr   r10, [lr, r2, lsl #2]    ; r10 = base[u+2] = obj
//   001b250c: lsls  r2, r6, #13              ; r2 = flags << 13
//   001b250e: bpl   #0x1b2580                ; (flags << 13) > 0 -> block 13
//   ── block 14 (0x1b2510): (flags << 13) <= 0 ──
//   001b2510: ldr   r2, [r3, #0x14]          ; r2 = recTable[0x14]
//   001b2512: cmp   r2, #0
//   001b2514: beq   #0x1b24dc                ; recTable[0x14] == 0 -> tail
//   001b2516: ldr   r6, [r3, #0x10]          ; r6 = recTable[0x10]
//   001b2518: ldr   r3, [r9, #0x18]          ; r3 = A[0x18]
//   001b251c: add   r6, r7                   ; r6 = recTable[0x10] + r7
//   001b251e: add   r6, r3                   ; r6 = X = + A[0x18]
//   001b2520: b     #0x1b24b4                ; -> shared block (objLinkPdb+store)
//   ── path C (0x1b2522): (flags & 0xe0000) == 0 ──
//   001b2522: ldr   r3, [r5]                 ; r3 = base = B[0]
//   001b2524: adds  r6, r2, #2               ; r6 = u + 2
//   001b2526: ldr   r2, [r1, #0xc]           ; r2 = rec[3] = idx
//   001b2528: ldr   r1, [r5, #0x3c]          ; r1 = pdb = B[0x3c]
//   001b252a: ldr   r0, [r3, r6, lsl #2]     ; r0 = base[u+2] = obj
//   001b252e: bl    #0x200fc4                ; objLinkPdb(obj, pdb, idx)
//   001b2532: ldr   r3, [r5, #0x40]          ; r3 = recTable (reload)
//   001b2534: ldr   r2, [r3, #0xb0]          ; r2 = recBase (reload)
//   001b2538: ldr   r0, [r3, #8]             ; r0 = recTable[2] = carSlot
//   001b253a: ldr   r1, [r2, r10]            ; r1 = recBase[u*4] = rec[0] = typeTag
//   001b253e: add   r10, r2                  ; r10 = &rec
//   001b2540: ldr   r2, [r10, #0xc]          ; r2 = rec[3] = idx (reload)
//   001b2544: cmp   r1, #4                   ; typeTag == 4?
//   001b2546: it    eq
//   001b2548:       [eq] ldr r0, [r5, #0x44] ; r0 = carFlags (106th instr)
//   001b254a: beq   #0x1b24dc                ; typeTag == 4 -> tail (r0=carFlags)
//   ── block 8 (0x1b254c): typeTag != 4, full store ──
//   001b254c: ldr   r1, [r9, #0x2a8]         ; r1 = A[0x2a8] = objectIdBase
//   001b2550: add   lr, r2, r0, lsl #5       ; lr = idx + carSlot*32
//   001b2554: ldr   r2, [r5]                 ; r2 = base = B[0]
//   001b2556: adds  r4, #1                   ; count++
//   001b2558: ldr   r0, [r5, #0x44]          ; r0 = carFlags
//   001b255a: ldr   r2, [r2, r6, lsl #2]     ; r2 = base[u+2] = obj
//   001b255e: add   r1, r1, lr, lsl #1       ; r1 = objBase + (idx+carSlot*32)*2
//   001b2562: movs  r6, #3
//   001b2564: mov   lr, #0
//   001b2568: str   r1, [r2, #0x11c]         ; obj[0x11c] = objId
//   001b256c: subs  r1, r0, #2               ; r1 = carFlags - 2
//   001b256e: cmp   r4, r1                   ; count vs (carFlags - 2)
//   001b2570: str   r6, [r2, #0x124]         ; obj[0x124] = 3
//   001b2574: str   lr, [r2, #0x120]         ; obj[0x120] = 0
//   001b2578: mov   r2, r4                   ; u = count
//   001b257a: bcc   #0x1b24e6                ; count < (carFlags - 2) -> loop head
//   001b257c: pop   {r3, r4, r5, r6, r7, r8, r9, r10, r11, pc}
//   ── block 13 (0x1b2580): (flags << 13) > 0 ──
//   001b2580: ldr   r2, [r3, #0x18]          ; r2 = recTable[0x18]
//   001b2582: cmp   r2, #0
//   001b2584: beq   #0x1b24dc                ; recTable[0x18] == 0 -> tail
//   001b2586: ldr   r6, [r3, #0x10]          ; r6 = recTable[0x10]
//   001b2588: ldr   r2, [r3, #0x14]          ; r2 = recTable[0x14]
//   001b258a: ldr   r3, [r11, #4]            ; r3 = A_word[C + 0x2d]
//   001b258e: add   r6, r7                   ; r6 = recTable[0x10] + r7
//   001b2590: add   r6, r2                   ; r6 = + recTable[0x14]
//   001b2592: add   r6, r3                   ; r6 = X = + A_word[C + 0x2d]
//   001b2594: b     #0x1b24b4                ; -> shared block (objLinkPdb+store)
//   001b2596: pop   {r3, r4, r5, r6, r7, r8, r9, r10, r11, pc}

// The shared block at 0x1b24b4 (reached by path A, block 13, block 14) does:
//   objLinkPdb(obj, pdb, X); obj[0x124] = 2; obj[0x120] = 0xba83126f;
//   obj[0x11c] = A[0x2a8] + (X + recTable[2]*32) * 2.
// (The store at 0x1b24d8: r6 = A[0x2a8] + (X + carSlot*32)*2, with X from the
// path and carSlot = recTable[2].)

#pragma once
#include <cstddef>
#include <cstdint>

namespace dgf {

namespace set_train_obj_link_detail {

// Seam: the objLinkPdb (0x200fc4) callee. The host binds impl_objLinkPdb
// (graphics/obj_link_pdb.h - same (void*, void*, int32_t) signature, so the
// bind is a direct `&dgf::impl_objLinkPdb`); the lock test binds a recorder.
// nullptr = unbound (the call is skipped, matching the wave convention).
using ObjLinkPdbFn = void (*)(void* obj, void* pdb, int32_t subIdx);
inline ObjLinkPdbFn s_objLinkPdb = nullptr;
inline void bindObjLinkPdb(ObjLinkPdbFn f) { s_objLinkPdb = f; }

// The exact ARM `lsls r2, flags, #13; bpl` test: the branch to the block-13
// variant is taken iff (flags << 13) is STRICTLY positive (N=0 AND Z=0).
// Ported with the exact ARM lsls+bpl semantics (signed > 0, NOT >= 0).
inline bool flagsShift13Positive(uint32_t flags) {
    return static_cast<int32_t>(flags << 13) > 0;
}

}  // namespace set_train_obj_link_detail

// impl_setTrainObjLink - the byte-exact port of __settrainobjlink (0x1b2478).
// A = _trainsys* (arg1), B = _trainobj* (arg2), C = the car index (arg3),
// r7 = the caller's ambient r7 (the "stale assetIndex"; path A refreshes it
// from the record idx, paths B/C leave it - matching the original's ambient
// r7 use).
inline void impl_setTrainObjLink(void* A_, void* B_, int C, uint32_t r7) {
    namespace stl = set_train_obj_link_detail;

    // Hardening (not in the original): a null A or B faults at the first
    // load. The original dereferences both unconditionally.
    if (A_ == nullptr || B_ == nullptr) return;
    uint32_t* A = static_cast<uint32_t*>(A_);
    uint32_t* B = static_cast<uint32_t*>(B_);

    // 0x1b247e: ldr r0, [B, #0x44]  r0 = carFlags
    const uint32_t carFlags = B[0x44 / 4];
    // 0x1b2482: cmp r0, #2
    // 0x1b2484: beq exit            if carFlags == 2, no cars -> return
    if (carFlags == 2) return;

    // 0x1b2488: add r11, r2(C), #0x2c
    // 0x1b2494: add r11, A, r11, lsl #2   r11 = A + 4*(C + 0x2c)
    const uint32_t* r11 = A + (static_cast<uint32_t>(C) + 0x2c);  // word ptr
    // 0x1b248c/0x1b2498: r8 = 0xba83126f (-0.001f, stored RAW)
    constexpr uint32_t kConstTag = 0xba83126f;
    // 0x1b2490: r2 = u = 0
    uint32_t u = 0;
    // 0x1b2492: ldr r3, [B, #0x40]  r3 = recTable
    const uint32_t* recTable = reinterpret_cast<const uint32_t*>(B[0x40 / 4]);
    // Hardening (not in the original): recTable is dereferenced at the loop
    // head (recTable[0xb0/4]); a null would fault.
    if (recTable == nullptr) return;
    // 0x1b249c: r4 = count = 0
    uint32_t count = 0;

    // base = B[0] (the objctl base array), pdbTok = B[0x3c] (the _pdbctl
    // token, a 32-bit pointer). The original re-reads B[0]/B[0x3c] inside
    // the loop; the values are loop-invariant, so read once (byte-equivalent).
    const uint32_t* base = reinterpret_cast<const uint32_t*>(B[0]);
    const uint32_t pdbTok = B[0x3c / 4];

    for (;;) {
        // ── loop head (0x1b24e6) ──
        // 0x1b24e6: ldr r1, [recTable, #0xb0]  recBase
        // 0x1b24ea: lsl r10, r2(u), #4         u*16 (bytes) = u*4 (words)
        // 0x1b24ee: add r1, r1, r10           r1 = &rec = recBase + u*4 (words)
        const uint32_t* rec =
            reinterpret_cast<const uint32_t*>(recTable[0xb0 / 4]) + (u << 2);
        // 0x1b24f0: ldr r6, [r1, #4]          r6 = rec[1] = flags
        const uint32_t flags = rec[1];

        if ((flags & 0xe0000u) == 0) {
            // ── path C (0x1b2522): the normal link ──
            // 0x1b2522: ldr r3, [B]           r3 = base
            // 0x1b2524: adds r6, r2(u), #2    r6 = u + 2
            const uint32_t u2 = u + 2;
            // 0x1b2526: ldr r2, [r1, #0xc]    r2 = rec[3] = idx
            const uint32_t idx = rec[3];
            // 0x1b2528: ldr r1, [B, #0x3c]    r1 = pdb
            // 0x1b252a: ldr r0, [r3, r6, lsl #2]  r0 = base[u+2] = obj
            const uint32_t obj = base[u2];
            // 0x1b252e: bl objLinkPdb(obj, pdb, idx)
            if (stl::s_objLinkPdb)
                stl::s_objLinkPdb(
                    reinterpret_cast<void*>(static_cast<uintptr_t>(obj)),
                    reinterpret_cast<void*>(static_cast<uintptr_t>(pdbTok)),
                    static_cast<int32_t>(idx));
            // 0x1b2532: ldr r3, [B, #0x40]    r3 = recTable (reload)
            // 0x1b2534: ldr r2, [r3, #0xb0]   r2 = recBase (reload)
            // 0x1b2538: ldr r0, [r3, #8]      r0 = recTable[2] = carSlot
            const uint32_t carSlot = recTable[2];
            // 0x1b253a: ldr r1, [r2, r10]     r1 = recBase[u*4] = rec[0] = typeTag
            const uint32_t typeTag = rec[0];
            // 0x1b253e: add r10, r2           r10 = &rec
            // 0x1b2540: ldr r2, [r10, #0xc]   r2 = rec[3] = idx (reload)
            // 0x1b2544: cmp r1, #4            compare typeTag with 4
            if (typeTag == 4) {
                // 0x1b2546: it eq
                // 0x1b2548: [eq] ldr r0, [B, #0x44]  r0 = carFlags
                // 0x1b254a: beq tail          -> tail (bound = carFlags - 2)
            } else {
                // ── block 8 (0x1b254c): typeTag != 4, the full store ──
                // 0x1b254c: ldr r1, [A, #0x2a8]  r1 = objectIdBase
                const uint32_t objBase = A[0x2a8 / 4];
                // 0x1b2550: add lr, r2(idx), r0(carSlot), lsl #5
                const uint32_t lr = idx + (carSlot << 5);
                // 0x1b2554: ldr r2, [B]           r2 = base
                // 0x1b2556: adds r4, #1           count++
                ++count;
                // 0x1b2558: ldr r0, [B, #0x44]    r0 = carFlags
                uint32_t* o = reinterpret_cast<uint32_t*>(base[u2]);
                // 0x1b255e: add r1, r1, lr, lsl #1
                // 0x1b2568: str r1, [o, #0x11c]   o[0x11c] = objBase + lr*2
                o[0x11c / 4] = objBase + (lr << 1);
                // 0x1b2562: movs r6, #3
                // 0x1b2570: str r6, [o, #0x124]   o[0x124] = 3
                o[0x124 / 4] = 3;
                // 0x1b2564: mov lr, #0
                // 0x1b2574: str lr, [o, #0x120]   o[0x120] = 0
                o[0x120 / 4] = 0;
                // 0x1b256c: subs r1, r0, #2       r1 = carFlags - 2
                // 0x1b256e: cmp r4(count), r1
                // 0x1b2578: mov r2, r4            u = count
                u = count;
                // 0x1b257a: bcc loop_head         if count < (carFlags - 2)
                if (count < (carFlags - 2)) continue;
                return;
            }
            // typeTag == 4: fall to the shared tail (bound = carFlags - 2)
        } else {
            // (flags & 0xe0000) != 0: path A or path B
            // 0x1b24f8: tst r6, #0x20000
            // 0x1b24fc: add r2, r2(u), #2       u2 = u + 2 (both A and B)
            const uint32_t u2 = u + 2;
            // 0x1b2500: bne pathA              if (flags & 0x20000) != 0
            if (flags & 0x20000u) {
                // ── path A (0x1b24a0): the main bank ──
                // 0x1b24a0: ldr r7, [r1, #0xc]  r7 = rec[3] (refresh)
                r7 = rec[3];
                // 0x1b24a2: ldr r6, [recTable, #0x10]  r6 = bank0
                const uint32_t bank0 = recTable[0x10 / 4];
                // 0x1b24a4: ldr r1, [B]           r1 = base
                // 0x1b24a6: ldr r10, [r1, r2, lsl #2]  r10 = base[u+2] = obj
                const uint32_t obj = base[u2];
                // 0x1b24aa: ldr r1, [B, #0x3c]    r1 = pdb
                // 0x1b24ac: cbz r6, tail          if bank0 == 0, tail (skip link)
                if (bank0 != 0) {
                    // 0x1b24ae: ldr r6, [A, #0x14]  r6 = A[0x14]
                    // 0x1b24b2: add r6, r7         X = A[0x14] + r7
                    const uint32_t X = A[0x14 / 4] + r7;
                    if (stl::s_objLinkPdb)
                        stl::s_objLinkPdb(
                            reinterpret_cast<void*>(static_cast<uintptr_t>(obj)),
                            reinterpret_cast<void*>(static_cast<uintptr_t>(pdbTok)),
                            static_cast<int32_t>(X));
                    uint32_t* o = reinterpret_cast<uint32_t*>(obj);
                    // 0x1b24be: movs r0, #2
                    o[0x124 / 4] = 2;
                    // 0x1b24ca: str r8, [r10, #0x120]
                    o[0x120 / 4] = kConstTag;
                    // 0x1b24d0/0x1b24d4/0x1b24d8: obj[0x11c] = objId
                    o[0x11c / 4] = A[0x2a8 / 4] + ((X + (recTable[2] << 5)) << 1);
                }
                // fall to the shared tail (bound = carFlags - 2)
            } else {
                // ── path B (0x1b2502): the variant banks (stale r7) ──
                // 0x1b2502: ldr lr, [B]           lr = base
                // 0x1b2506: ldr r1, [B, #0x3c]    r1 = pdb
                // 0x1b2508: ldr r10, [lr, r2, lsl #2]  r10 = base[u+2] = obj
                const uint32_t obj = base[u2];
                // 0x1b250c: lsls r2, r6(flags), #13
                // 0x1b250e: bpl block13         if (flags << 13) > 0
                if (stl::flagsShift13Positive(flags)) {
                    // ── block 13 (0x1b2580) ──
                    // 0x1b2580: ldr r2, [recTable, #0x18]
                    const uint32_t guard13 = recTable[0x18 / 4];
                    // 0x1b2582: cmp r2, #0
                    // 0x1b2584: beq tail          if guard13 == 0, tail
                    if (guard13 != 0) {
                        // 0x1b2586: ldr r6, [recTable, #0x10]  recTable[0x10]
                        // 0x1b2588: ldr r2, [recTable, #0x14]  recTable[0x14]
                        // 0x1b258a: ldr r3, [r11, #4]          A_word[C + 0x2d]
                        const uint32_t X = recTable[0x10 / 4]
                            + r7
                            + recTable[0x14 / 4]
                            + r11[1];
                        if (stl::s_objLinkPdb)
                            stl::s_objLinkPdb(
                                reinterpret_cast<void*>(static_cast<uintptr_t>(obj)),
                                reinterpret_cast<void*>(static_cast<uintptr_t>(pdbTok)),
                                static_cast<int32_t>(X));
                        uint32_t* o = reinterpret_cast<uint32_t*>(obj);
                        o[0x124 / 4] = 2;
                        o[0x120 / 4] = kConstTag;
                        o[0x11c / 4] = A[0x2a8 / 4] + ((X + (recTable[2] << 5)) << 1);
                    }
                    // fall to the shared tail
                } else {
                    // ── block 14 (0x1b2510) ──
                    // 0x1b2510: ldr r2, [recTable, #0x14]
                    const uint32_t guard14 = recTable[0x14 / 4];
                    // 0x1b2512: cmp r2, #0
                    // 0x1b2514: beq tail          if guard14 == 0, tail
                    if (guard14 != 0) {
                        // 0x1b2516: ldr r6, [recTable, #0x10]  recTable[0x10]
                        // 0x1b2518: ldr r3, [A, #0x18]         A[0x18]
                        const uint32_t X = recTable[0x10 / 4] + r7 + A[0x18 / 4];
                        if (stl::s_objLinkPdb)
                            stl::s_objLinkPdb(
                                reinterpret_cast<void*>(static_cast<uintptr_t>(obj)),
                                reinterpret_cast<void*>(static_cast<uintptr_t>(pdbTok)),
                                static_cast<int32_t>(X));
                        uint32_t* o = reinterpret_cast<uint32_t*>(obj);
                        o[0x124 / 4] = 2;
                        o[0x120 / 4] = kConstTag;
                        o[0x11c / 4] = A[0x2a8 / 4] + ((X + (recTable[2] << 5)) << 1);
                    }
                    // fall to the shared tail
                }
            }
        }
        // ── shared tail (0x1b24dc): bound = carFlags - 2 on EVERY path ──
        // (r0 = carFlags on every path into the tail: unchanged on A/B1/B2,
        //  reloaded via the it eq at 0x1b2548 on the typeTag==4 path C.)
        // 0x1b24dc: adds r4, #1           count++
        ++count;
        // 0x1b24de: subs r1, r0, #2       r1 = carFlags - 2
        // 0x1b24e0: cmp r4(count), r1
        // 0x1b24e2: mov r2, r4            u = count
        u = count;
        // 0x1b24e4: bcs exit              if count >= (carFlags - 2), return
        if (count >= (carFlags - 2)) return;
        // fall through to the loop head
    }
}

}  // namespace dgf
