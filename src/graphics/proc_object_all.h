// src/graphics/proc_object_all.h - the byte-exact port of __procobjectall
// (0x20174c), the per-frame object-processing driver (the object all-link
// walk). Every frame it reads the process-global object-pool bounds
// (objctl/obj_end, 0x6e17c8/0x6e17cc), walks the 0x130-byte _objctl pool
// twice, then yields one frame (ttDelayTask(1)). Pass 1 renders every
// "active, non-hidden" object via __rendobj; pass 2 re-checks the same gate
// (the flags word is RE-READ, because __rendobj may have changed state
// mid-pass) and resets the per-frame computed/bound words
// (+0xc4 computedFlag = 0, +0xdc bound = 0xfffffffe = "unchecked").
//
// Source of truth: Ghidra program `dgf` - __procobjectall @ 0x20174c (ARM;
// even entry, 4-byte instructions, 43 instructions, 14 basic blocks, 2
// calls, body 0x20174c..0x2017b8 = 112 bytes; the last `b 0x20175a` at
// 0x2017b8 is the infinite do-while back-edge). No static xref to
// 0x20174c exists (Ghidra-verified): the task is registered at runtime.
// Raw disassembly (GROUND TRUTH), verified instruction-by-instruction:
//
//   0020174c: push {r4,r5,r6,lr}          ; prologue (r4 = p1, r5 = base,
//                                          ; r6 = 0xfffffffe, r2 = end)
//   0020174e: movw r5,#0x17c8             ; r5 = 0x6e17c8
//   00201752: mvn r6,#0x1                 ; r6 = 0xfffffffe (bound sentinel)
//   00201756: movt r5,#0x6e               ; r5 = 0x6e17c8
//   0020175a: ldr r4,[r5,#0x0]            ; r4 = objctl (pool start)
//   0020175c: ldr r2,[r5,#0x4]            ; r2 = obj_end (pool end)
//   0020175e: cmp r4,r2                   ; start vs end (UNSIGNED)
//   00201760: bcc 0x20176c                ; start < end -> pass 1
//   00201762: b 0x2017b2                  ; empty pool -> ttDelayTask
//   00201764: add.w r4,r4,#0x130          ; (pass 1 SKIP path) p += 0x130
//   00201768: cmp r4,r2                   ; p vs end (UNSIGNED; end NOT
//                                          ; re-read on the skip path)
//   0020176a: bcs 0x201786                ; p >= end -> pass 2
//   0020176c: ldr r3,[r4,#0x0]            ; v = p[0x00] (flags)
//   0020176e: cmp r3,#0x0
//   00201770: bge 0x201764                ; v >= 0 (SIGNED) -> skip
//   00201772: lsls r3,r3,#0x1             ; v << 1 (bit 30 -> sign)
//   00201774: bmi 0x201764                ; bit 30 set -> skip
//   00201776: mov r0,r4                   ; r0 = p (the __rendobj arg)
//   00201778: add.w r4,r4,#0x130          ; p += 0x130 (BEFORE the call)
//   0020177c: bl 0x201478                 ; __rendobj(p)
//   00201780: ldr r2,[r5,#0x4]            ; end RE-READ (the call clobbers
//                                          ; r2; the pool can grow mid-pass)
//   00201782: cmp r4,r2                   ; p vs end (UNSIGNED)
//   00201784: bcc 0x20176c                ; p < end -> pass 1 body
//   00201786: ldr r3,[r5,#0x0]            ; (pass 2) p2 = objctl RE-READ
//   00201788: cmp r3,r2                   ; p2 vs end (the CARRIED end:
//                                          ; the last 0x201780 re-read, or
//                                          ; the top read if no rendobj ran)
//   0020178a: bcc 0x201796                ; p2 < end -> pass 2 body
//   0020178c: b 0x2017b2                  ; empty -> ttDelayTask
//   0020178e: add.w r3,r3,#0x130          ; (pass 2 SKIP path) p2 += 0x130
//   00201792: cmp r3,r2                   ; p2 vs end (UNSIGNED)
//   00201794: bcs 0x2017b2                ; p2 >= end -> ttDelayTask
//   00201796: ldr r1,[r3,#0x0]            ; v = p2[0x00] (flags RE-READ)
//   00201798: cmp r1,#0x0
//   0020179a: bge 0x20178e                ; v >= 0 (SIGNED) -> skip
//   0020179c: ands r1,r1,#0x40000000      ; r1 = v & 0x40000000
//   002017a0: bne 0x20178e                ; bit 30 set -> skip
//   002017a2: str.w r1,[r3,#0xc4]         ; p2[0xc4] = r1 (== 0: the gate
//                                          ; cleared bit 30; computedFlag)
//   002017a6: add.w r3,r3,#0x130          ; p2 += 0x130
//   002017aa: str.w r6,[r3,#-0x54]        ; p2[0xdc] = 0xfffffffe (the store
//                                          ; is [r3,#-0x54] with r3 = p2+0x130)
//   002017ae: cmp r3,r2                   ; p2 vs end (UNSIGNED)
//   002017b0: bcc 0x201796                ; p2 < end -> pass 2 body
//   002017b2: movs r0,#0x1
//   002017b4: bl 0x198e1c                 ; ttDelayTask(1)
//   002017b8: b 0x20175a                  ; -> top (infinite do-while)
//
// Decode notes:
//   * Both passes share one gate on the flags word (p[0x00]):
//         bit 31 set (signed < 0) AND bit 30 clear
//       i.e. (v & 0xC0000000) == 0x80000000. Pass 1 tests it with
//       cmp/bge + lsls/bmi; pass 2 with cmp/bge + ands/bne — different
//       instruction forms, identical predicate.
//   * The bounds are 32-bit UNSIGNED pointer compares (bcc/bcs). The pool
//     is one contiguous allocation, so the host pointer compare `p < end`
//     is the same predicate.
//   * Pass 1 re-reads obj_end only AFTER an actual __rendobj call (r2 is
//     call-clobbered and the pool can grow mid-pass); the skip path compares
//     against the last read value. Pass 2 never re-reads end — it uses the
//     CARRIED end from pass 1 — but it DOES re-read objctl (0x201786).
//   * Pass 2 re-reads the flags word (0x201796): an object that __rendobj
//     deactivated in pass 1 (bit 31 cleared) is NOT reset.
//   * The +0xdc store (0xfffffffe = -2, the "bound unchecked" sentinel; see
//     train_objctl.h `bound`) is emitted as [r3,#-0x54] AFTER p2 has been
//     advanced by 0x130 — it targets the object just processed.
//   * The +0xc4 store (0x2017a2) writes the register r1 = v & 0x40000000,
//     which the gate at 0x2017a0 proved to be 0.
//   * There is NO literal pool and no float constant: the only immediates
//     are the movw/movt base (0x6e17c8), mvn r6,#0x1 (0xfffffffe), the
//     0x130 stride, and the 0x40000000 mask.
//   * The original never returns: the `b 0x20175a` back-edge makes it
//     `do { <body> } while(true)`. Following the prockanji.h / test_process.h
//     convention, the port exposes one_pass() (the loop body, 0x20175a..
//     0x2017b4) and impl_procObjectAll() = for(;;) one_pass(). The host
//     frame loop drives one_pass() once per frame; impl_procObjectAll is
//     the original as a whole (never-returning task entry).
//
// Callees:
//   - __rendobj (0x201478): __rendobj(_objctl*) — one arg, the object
//     pointer (r0). The port passes the host-side object pointer.
//   - ttDelayTask (0x198e1c): ttDelayTask(int) — called with 1, every frame,
//     unconditionally (even for an empty pool).
//
// Globals (both pointer WORDS, zero-initialized in the image):
//   - 0x6e17c8 objctl  — the pool start (_objctl*).
//   - 0x6e17cc obj_end — the pool end (one past the last object).
//
// Object layout (0x130-byte _objctl, see train_objctl.h):
//   +0x000 flags         — the gate word (bit 31 active, bit 30 hidden)
//   +0x0c4 computedFlag  — reset to 0 in pass 2
//   +0x0dc bound         — reset to 0xfffffffe in pass 2
//
// UNBOUND in the host: the seams below are nullptr by default. The host
// binds s_rendobj/s_ttDelayTask to the landed native_ports.h targets and
// points p_objctl/p_obj_end at its real mirrors; the lock test binds
// recorders and fixture words.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dgf {

namespace proc_object_all_detail {

// -- Sub-call seams (original signatures; the host binds the landed
//    native_ports.h targets, the test binds recorders) ----------------------
using RendobjFn = void (*)(void*);  // 0x201478 __rendobj(_objctl*) (host obj ptr)
using DelayFn   = void (*)(int);    // 0x198e1c ttDelayTask(int)

inline RendobjFn s_rendobj = nullptr;
inline DelayFn   s_ttDelayTask = nullptr;

inline void bindRendobj(RendobjFn f)   { s_rendobj = f; }
inline void bindTtDelayTask(DelayFn f) { s_ttDelayTask = f; }

// -- Global-data seams (pointer-to-slot; the host points these at its real
//    mirrors, the test at fixtures. nullptr = unbound) -----------------------
// The original's 0x6e17c8/0x6e17cc are pointer WORDS; the slot holds the
// address of the word so the per-frame re-reads (0x20175a/0x20175c/0x201780/
// 0x201786) are observable (a mid-pass word change is picked up, exactly
// like the original).
inline void** p_objctl = nullptr;   // 0x6e17c8 the objctl word (pool start)
inline void** p_obj_end = nullptr;  // 0x6e17cc the obj_end word (pool end)

// The object stride (the original steps p += 0x130 in both passes).
constexpr std::size_t kStride = 0x130;

// Little-endian 32-bit access on the raw pool bytes (the original's order).
inline uint32_t rd32(const std::byte* p, std::size_t o) {
    uint32_t v; std::memcpy(&v, p + o, 4); return v;
}
inline void wr32(std::byte* p, std::size_t o, uint32_t v) {
    std::memcpy(p + o, &v, 4);
}

// The gate shared by both passes (flags word): bit 31 set AND bit 30 clear.
inline bool gatePasses(int32_t v) {
    return v < 0 && (static_cast<uint32_t>(v) & 0x40000000u) == 0;
}

// The original's do-while body (0x20175a..0x2017b4): one frame. impl_
// procObjectAll is `for(;;) one_pass()` (the back-edge `b 0x20175a` is the
// only thing NOT ported into one_pass — it is the loop itself).
//
// Hardening (not in the original, which faults on a null bound word): an
// unbound pool (nullptr word or null pool pointer) skips both walks; the
// ttDelayTask(1) tail is UNCONDITIONAL in the original, so it still runs.
inline void one_pass() {
    // 0x20175a/0x20175c: the pool bounds, re-read at every frame (r5 =
    // 0x6e17c8; [r5,#0x0] = objctl, [r5,#0x4] = obj_end).
    std::byte* start = p_objctl ? static_cast<std::byte*>(*p_objctl) : nullptr;
    std::byte* end   = p_obj_end ? static_cast<std::byte*>(*p_obj_end) : nullptr;
    if (start && end && start < end) {  // 0x20175e/0x201760 (bcc, unsigned)
        // ── pass 1 (0x20176c..0x201784): __rendobj over the pool ─────────
        std::byte* p = start;
        for (;;) {
            // 0x20176c-74: v = p[0]; gate = v < 0 && !(v & 0x40000000).
            const int32_t v = static_cast<int32_t>(rd32(p, 0));
            if (gatePasses(v)) {
                std::byte* target = p;           // 0x201776 mov r0,r4
                p += kStride;                    // 0x201778 add (before call)
                if (s_rendobj) s_rendobj(target);  // 0x20177c bl __rendobj
                end = p_obj_end ?                // 0x201780 ldr (RE-READ)
                        static_cast<std::byte*>(*p_obj_end) : end;
                if (p < end) continue;           // 0x201782-84 (bcc)
                break;                           // fall to pass 2 (0x201786)
            }
            p += kStride;                        // 0x201764 add (skip path)
            if (p >= end) break;                 // 0x201768-6a (bcs, unsigned)
        }
        // ── pass 2 (0x201786..0x2017b0): reset the per-frame words ───────
        // 0x201786: objctl RE-READ; 0x201788: p2 vs the CARRIED end.
        std::byte* p2 = p_objctl ? static_cast<std::byte*>(*p_objctl) : nullptr;
        if (p2 && p2 < end) {
            for (;;) {
                // 0x201796-a0: v = p2[0] RE-READ; same gate as pass 1.
                const int32_t v = static_cast<int32_t>(rd32(p2, 0));
                if (gatePasses(v)) {
                    std::byte* cur = p2;         // the object being reset
                    wr32(cur, 0xc4, 0);          // 0x2017a2 str r1,[r3,#0xc4]
                                                 // (r1 = v & 0x40000000 == 0)
                    p2 += kStride;               // 0x2017a6 add
                    wr32(cur, 0xdc, 0xfffffffeu);  // 0x2017aa str r6,[r3,#-0x54]
                    if (p2 < end) continue;      // 0x2017ae-b0 (bcc)
                    break;                       // fall to the tail (0x2017b2)
                }
                p2 += kStride;                   // 0x20178e add (skip path)
                if (p2 >= end) break;            // 0x201792-94 (bcs, unsigned)
            }
        }
    }
    // 0x2017b2/0x2017b4: ttDelayTask(1) — unconditional every frame.
    if (s_ttDelayTask) s_ttDelayTask(1);
}

}  // namespace proc_object_all_detail

// The original as a whole: the never-returning task entry (0x20174c,
// `do { one_pass() } while(true)`). The production host does NOT call this —
// it is unbound and non-returning; the host frame loop drives
// proc_object_all_detail::one_pass() once per frame instead (the
// prockanji.h / test_process.h convention).
inline void impl_procObjectAll() {
    for (;;) proc_object_all_detail::one_pass();
}

}  // namespace dgf
