// src/graphics/dispbg.h — the byte-exact port of DispBG (0x19850d), the
// background-window driver: it stamps the sprite BG (SetSpriteBG(param_1)),
// then runs a full fade-in on the default AL screen (ALFadeImp::CreateIn on
// the black colour, 1 frame-flag, 0x3c steps, the 0x1000 fixnum block, the
// current DefaultScreen), polls ALFade::IsTerminated (yielding through the
// global ALYield_ function pointer) until the fade ends or the
// ALSystemImp::TerminateFlag byte goes non-zero, burns a 0xf0 (240) yield
// settle countdown (skipped if the flag was non-zero at fade exit), then
// runs the matching fade-out (ALFadeImp::CreateOut — whose 5th "screen"
// argument is the literal 0x1000 on BOTH paths, an original quirk kept
// here), polls again, and finally destroys the BG sprite object when its
// keep-word (obj+0x38 → +0x824) is 0.
//
// Source of truth: Ghidra program `dgf` — DispBG @ 0x19850d (Thumb; the
// disassembly lists the entry at 0x19850c, 154 instructions, body to
// 0x1986b9). Raw disassembly (GROUND TRUTH) verified instruction-by-
// instruction:
//
//   0019850c: push {r4,r5,r6,r7,r8,r9,r10,lr}
//   00198510: movw r9, #0x7ab4   ┐
//   00198514: sub sp, #0x18
//   00198516: movt r9, #0x73     │ r9 = 0x737ab4 (DefaultScreen slot)
//   0019851a: bl 0x001983b0      │ SetSpriteBG(param_1) -> r0
//   0019851e: ldr.w r4, [r9,#0x0]│ r4 = DefaultScreen
//   00198522: movs r3, #0x0
//   00198524: mov r7, r0         │ r7 = SetSpriteBG result
//   00198526: str r3, [sp,#0x8]  │ handle slot ([sp+8]) = 0
//   00198528: cmp r4, #0x0
//   0019852a: beq.w 0x00198680   │ screen null -> CreateIn null path
//   0019852e: ldr.w r3, [r4,#0x128] │ sub = screen->+0x128
//   00198532: cmp r3, #0x0
//   00198534: beq.w 0x0019866e   │ sub null -> vtbl[0] init fallback
//   00198538: ldr r3, [r3,#0x4]  │ r3 = *(sub+4)  (DEAD scratch value, see
//   0019853a: mov.w r2, #0x1000  │   below — the decompiler mis-attributed
//   0019853e: add.w r8, sp, #0x18│   it to the CreateIn 5th arg)
//   00198542: movw r0, #0x12cc   ┐
//   00198546: str.w r2, [r8,#-0x8]! │ block[sp+0x10] = 0x1000; r8 = sp+0x10
//   0019854a: movt r0, #0x73     │ r0 = 0x7312cc (black colour object addr)
//   0019854e: str r3, [sp,#0x0]  │ [sp+0] = *(sub+4) (DEAD scratch store)
//   00198550: movs r1, #0x1
//   00198552: mov r3, r8         │ r3 = block
//   00198554: movs r2, #0x3c
//   00198556: bl 0x002a4294      │ ALFadeImp::CreateIn(0x7312cc, 1, 0x3c,
//   0019855a: ldr.w r3, [r0,#0x90]│   block, r4=DefaultScreen) -> r0
//   0019855e: mov r4, r0
//   00198560: cmp r3, #0x0
//   00198562: beq 0x00198620
//   ── (main path continues at 00198564) ──
//   00198564: add r6, sp,#0x18   │ r6 = original sp (S)
//   00198566: movw r5, #0xedc9   ┐
//   0019856a: movw r4, #0x3458   ┐
//   0019856e: str.w r3, [r6,#-0x10]! │ handle slot = r3; r6 = S-0x10
//   00198572: movt r5, #0x72     │ r5 = 0x72edc9 (TerminateFlag byte)
//   00198576: movt r4, #0x73     │ r4 = 0x733458 (ALYield_ fn-pointer slot)
//   0019857a: b 0x00198582       │ (skip the first yield)
//   ── wait loop 1 ────────────────────────────────────────────────────────
//   0019857c: cbnz r2, 0x0019858e│ flag != 0 -> exit to the countdown
//   0019857e: ldr r3, [r4,#0x0]
//   00198580: blx r3             │ (*ALYield_)()
//   00198582: mov r0, r6         │ r0 = &handle slot
//   00198584: bl 0x002a3d54      │ ALFade::IsTerminated(this=&slot) -> r0
//   00198588: ldrb r2, [r5,#0x0] │ r2 = TerminateFlag (re-read EVERY pass)
//   0019858a: cmp r0, #0x0
//   0019858c: beq 0x0019857c     │ not terminated -> loop
//   ── settle countdown (240 yields) ──────────────────────────────────────
//   0019858e: movw r10, #0x3458  ┐
//   00198592: movs r4, #0xf0     │ i = 0xf0
//   00198594: movt r10, #0x73    │ r10 = 0x733458
//   00198598: cbnz r2, 0x001985aa│ flag (as read at exit) != 0 -> SKIP
//   0019859a: ldr.w r2, [r10,#0x0]
//   0019859e: blx r2             │ (*ALYield_)()
//   001985a0: subs r4, #0x1
//   001985a2: beq 0x001985aa     │ i == 0 -> done (240 yields total)
//   001985a4: ldrb r2, [r5,#0x0]
//   001985a6: cmp r2, #0x0
//   001985a8: beq 0x0019859a
//   ── CreateOut phase ────────────────────────────────────────────────────
//   001985aa: ldr.w r4, [r9,#0x0]│ r4 = DefaultScreen (RE-READ)
//   001985ae: movs r3, #0x0
//   001985b0: str r3, [sp,#0x8]  │ handle slot = 0 (RESET)
//   001985b2: cmp r4, #0x0
//   001985b4: beq 0x19863c       │ screen null -> CreateOut null path
//   001985b6: ldr.w r3, [r4,#0x128]
//   001985ba: cmp r3, #0x0
//   001985bc: beq 0x19862c       │ sub null -> vtbl[0] init fallback
//   001985be: ldr r2, [r3,#0x4]  │ *(sub+4) (DEAD scratch value)
//   001985c0: movw r0, #0x12cc   ┐
//   001985c4: mov r3, r8         │ r3 = block (r8 still S-0x10 from phase 1)
//   001985c6: mov.w r4, #0x1000  │ r4 = 0x1000  (CreateOut 5th arg, BOTH
//   001985ca: movt r0, #0x73     │   paths — an original quirk)
//   001985ce: movs r1, #0x1
//   001985d0: str r2, [sp,#0x0]  │ [sp+0] = *(sub+4) (DEAD scratch store)
//   001985d2: movs r2, #0x3c
//   001985d4: str r4, [sp,#0x10] │ block[0] = 0x1000 (re-store)
//   001985d6: bl 0x002a44ec      │ ALFadeImp::CreateOut(0x7312cc, 1, 0x3c,
//   001985da: ldr.w r3, [r0,#0x90]│   block, 0x1000) -> r0
//   001985de: mov r4, r0
//   001985e0: cbz r3, 0x198614
//   ── (main path continues at 001985e2) ──
//   001985e2: movw r4, #0x3458   ┐
//   001985e6: str r3, [sp,#0x8]  │ handle slot = r3
//   001985e8: movt r4, #0x73     │ r4 = 0x733458 (reload for the yield)
//   001985ec: b 0x001985f6       │ (skip the first yield)
//   ── wait loop 2 (same shape as loop 1) ────────────────────────────────
//   001985ee: ldrb r3, [r5,#0x0]
//   001985f0: cbnz r3, 0x00198600
//   001985f2: ldr r3, [r4,#0x0]
//   001985f4: blx r3             │ (*ALYield_)()
//   001985f6: mov r0, r6
//   001985f8: bl 0x002a3d54      │ ALFade::IsTerminated(this=&slot)
//   001985fc: cmp r0, #0x0
//   001985fe: beq 0x001985ee
//   ── teardown ───────────────────────────────────────────────────────────
//   00198600: ldr r0, [r7,#0x4]  │ obj = *(SetSpriteBG result + 4)
//   00198602: ldr r3, [r0,#0x38]
//   00198604: ldr.w r3, [r3,#0x824] │ keep = *(*(obj+0x38) + 0x824)
//   00198608: cbnz r3, 0x0019860e
//   0019860a: bl 0x0024a374      │ ALUpdaterImp::Destroy(obj)
//   0019860e: add sp, #0x18
//   00198610: pop.w {r4,r5,r6,r7,r8,r9,r10,pc}  (RETURN)
//   ── GetHandle fixups (shared shape) ────────────────────────────────────
//   00198620: bl 0x0024bf88      │ ALUpdaterImp::GetHandle(fadeIn) -> r0
//   00198624: str.w r0, [r4,#0x90] │ fadeIn->+0x90 = handle
//   00198628: mov r3, r0
//   0019862a: b 0x00198564
//   00198614: bl 0x0024bf88      │ ALUpdaterImp::GetHandle(fadeOut) -> r0
//   00198618: str.w r0, [r4,#0x90] │ fadeOut->+0x90 = handle
//   0019861c: mov r3, r0
//   0019861e: b 0x001985e2
//   ── sub-null init fallbacks (vtbl[0](screen)) ──────────────────────────
//   0019862c: ldr r3, [r4,#0x0]  │ (CreateOut path) vtbl = *screen
//   0019862e: mov r0, r4
//   00198630: ldr r3, [r3,#0x0]
//   00198632: blx r3             │ vtbl[0](screen)
//   00198634: ldr.w r3, [r4,#0x128] │ sub = screen->+0x128 (RE-READ)
//   00198638: cmp r3, #0x0
//   0019863a: bne 0x1985be       │ (still 0 -> CreateOut null path)
//   0019866e: ldr r3, [r4,#0x0]  │ (CreateIn path, identical shape)
//   00198670: mov r0, r4
//   00198672: ldr r3, [r3,#0x0]
//   00198674: blx r3
//   00198676: ldr.w r3, [r4,#0x128]
//   0019857a... (continues per the pattern above)
//   0019867c: bne.w 0x198538
//   ── CreateIn null path (also reached when init FAILED to set sub) ─────
//   00198680: mov.w r3, #0x1000
//   00198684: add.w r8, sp, #0x18
//   00198688: movs r2, #0x0
//   0019868a: movw r0, #0x12cc
//   0019868e: str.w r3, [r8,#-0x8]! │ block[0] = 0x1000
//   00198692: movt r0, #0x73
//   00198696: mov r3, r8
//   00198698: str r2, [sp,#0x0]  │ [sp+0] = 0 (dead scratch)
//   0019869a: movs r1, #0x1
//   0019869c: movs r2, #0x3c
//   0019869e: bl 0x002a4294      │ CreateIn(0x7312cc, 1, 0x3c, block, r4)
//   001986a2: ldr.w r3, [r0,#0x90]
//   001986a6: mov r4, r0
//   001986a8: cmp r3, #0x0
//   001986aa: bne.w 0x00198564
//   001986ae: bl 0x0024bf88      │ GetHandle fixup
//   001986b2: mov r3, r0
//   001986b4: str.w r0, [r4,#0x90]
//   001986b8: b 0x00198564
//   ── CreateOut null path ────────────────────────────────────────────────
//   0019863c: movs r2, #0x0
//   0019863e: movw r0, #0x12cc
//   00198642: mov r3, r8
//   00198644: str r2, [sp,#0x0]  │ [sp+0] = 0 (dead scratch)
//   00198646: mov.w r4, #0x1000  │ r4 = 0x1000 (CreateOut 5th arg)
//   0019864a: movt r0, #0x73
//   0019864e: movs r1, #0x1
//   00198650: movs r2, #0x3c
//   00198652: str r4, [sp,#0x10] │ block[0] = 0x1000
//   00198654: bl 0x002a44ec      │ CreateOut(0x7312cc, 1, 0x3c, block,
//   00198658: ldr.w r3, [r0,#0x90]│   r4=0x1000)
//   0019865c: mov r4, r0
//   0019865e: cmp r3, #0x0
//   00198660: bne 0x001985e2
//   00198662: bl 0x0024bf88
//   00198666: mov r3, r0
//   00198668: str.w r0, [r4,#0x90]
//   0019866c: b 0x001985e2
//
// ── Decode facts (verified against the callee decompiles) ────────────────
//   * CreateIn/CreateOut signature (decompiled 0x2a4294 / 0x2a44ec):
//         (void* colourObj, int frameFlag, uint steps, uint32_t* block,
//          void* screen)
//     The 5th arg is r4 at the call. The decompiler's `*(iVar4+4)` rendering
//     is WRONG: it mis-attributed the dead [sp+0] scratch stores. The r4
//     history in the disassembly is unambiguous:
//       - CreateIn: r4 is NEVER modified between the 0x19851e load and the
//         call on any path -> 5th arg = DefaultScreen (0 on the direct-null
//         path; the NON-NULL screen object even on the failed-init path,
//         where r4 still holds screen).
//       - CreateOut: r4 = 0x1000 on both paths (0x1985c6 / 0x198646), set
//         immediately before the call. The original passes 0x1000 (a low
//         memory address, valid on the original console) as the screen —
//         kept byte-exact here.
//   * The [sp+0] scratch stores (0x19854e / 0x1985d0 / 0x198698 / 0x198644)
//     write *(sub+4) or 0 to the frame's bottom word; NO callee reads it
//     (the frame bottom is below the block and slot passed as args), so the
//     port omits the dead stores (documented, not observable).
//   * block: 8 bytes at sp+0x10; block[0] = 0x1000 (the callee reads it as
//     a float — a denormal — ALFRect x0); block[1] is stale stack in the
//     original (never read) — zeroed here for determinism.
//   * IsTerminated (decompiled 0x2a3d54): `bool ALFade::IsTerminated()
//     const` — reads [this]; the disassembly passes r0 = &handle-slot, so
//     the seam takes the ADDRESS of the handle word (handle == 0 returns
//     true inside the callee).
//   * GetHandle (0x24bf88): int GetHandle(obj) — the handle is cached at
//     obj+0x90 (the 2*sizeof(ALUpdaterImp) word; sizeof = 0x48 per the
//     decompiler's pAVar3[2].gap0).
//   * SetSpriteBG (0x1983b0): int SetSpriteBG(uint) — returns the sprite
//     sub-object (stored in r7; the teardown reads [r7+4]).
//   * Wait-loop shape (both loops, entry skips the first yield):
//         do { if (IsTerminated(&slot)) break;
//              if (TerminateFlag) break;      (re-read every pass)
//              (*ALYield_)(); } while (1);
//     The countdown (0x19858e..a8) runs only when the flag as read at loop
//     exit is 0: yield(); i--; if (i==0) break; if (flag) break; — i =
//     0xf0, i.e. up to 240 yields.
//
// ── Process-globals (seams) ───────────────────────────────────────────────
//   0x737ab4  DefaultScreen  void*  — ALScreenImp* slot (the decompiler's
//                                     ALFadeImp::DefaultScreen); the screen
//                                     sub-object lives at +0x128
//   0x733458  ALYield_       void*  — yield function pointer, called as
//                                     (*ptr)()
//   0x72edc9  TerminateFlag  u8     — read with ldrb every poll pass
//   0x7312cc  — NOT read through: the address of the black ALColorUM
//                                     object is passed AS an argument to
//                                     CreateIn/CreateOut (constant)
//
// ── Porting conventions (matching auto_run_init.h / map_read.h) ───────────
//  * Byte-exact = the behaviour: the control flow + the exact operation
//    sequence and arguments (the 32-bit addresses above are the audit
//    trail; on this 64-bit host the seam args that were 32-bit constants
//    keep their original values: 0x7312cc and 0x1000).
//  * Every callee is a STATIC/function seam (bindable function pointer);
//    an unbound seam is null-guarded. For the poll loops an unbound
//    IsTerminated is treated as "terminated" (loop exits) so an unbound
//    build cannot spin; an unbound yield slot / pointer is skipped.
//  * Every process-global slot is a bindable slot pointer; the test binds
//    fixtures, the host binds the production mirrors at integration.
//  * Hardening (not in the original, noted per site): null screen /
//    null SetSpriteBG result / null obj / null mid pointers skip the
//    dependent dereference instead of faulting.
//
// ── UNBOUND in the host (not live setup) ──────────────────────────────────
//  The stub dgf::DispBG(unsigned int) in native_ports.h:7656 is replaced by
//  a forwarder to impl_DispBG at integration; the seams are bound there.
//  Until then the byte-exact test (tests/dispbg_test.cpp) is the only
//  consumer.
#pragma once

#include <cstdint>

namespace dgf {

namespace dispbg_detail {

// ── Function seams (original addresses, exact call shapes) ────────────────
// SetSpriteBG(uint) -> sprite sub-object (0x1983b0)
using SetSpriteBGFn = void* (*)(uint32_t);
inline SetSpriteBGFn s_setSpriteBG = nullptr;
inline void bindSetSpriteBG(SetSpriteBGFn f) { s_setSpriteBG = f; }

// ALFadeImp::CreateIn(colour, frameFlag, steps, block, screen) -> fade obj
// (0x2a4294)
using ALFadeCreateInFn =
    void* (*)(void* colour, int32_t frameFlag, uint32_t steps, void* block,
              void* screen);
inline ALFadeCreateInFn s_alFadeCreateIn = nullptr;
inline void bindALFadeCreateIn(ALFadeCreateInFn f) { s_alFadeCreateIn = f; }

// ALFadeImp::CreateOut — same shape (0x2a44ec)
using ALFadeCreateOutFn =
    void* (*)(void* colour, int32_t frameFlag, uint32_t steps, void* block,
              void* screen);
inline ALFadeCreateOutFn s_alFadeCreateOut = nullptr;
inline void bindALFadeCreateOut(ALFadeCreateOutFn f) {
    s_alFadeCreateOut = f;
}

// ALUpdaterImp::GetHandle(obj) -> handle (0x24bf88)
using ALUpdaterGetHandleFn = int32_t (*)(void* obj);
inline ALUpdaterGetHandleFn s_getHandle = nullptr;
inline void bindALUpdaterGetHandle(ALUpdaterGetHandleFn f) {
    s_getHandle = f;
}

// ALFade::IsTerminated(this = &handle word) -> bool (0x2a3d54)
using ALFadeIsTerminatedFn = bool (*)(void* handleSlot);
inline ALFadeIsTerminatedFn s_isTerminated = nullptr;
inline void bindALFadeIsTerminated(ALFadeIsTerminatedFn f) {
    s_isTerminated = f;
}

// ALUpdaterImp::Destroy(obj) (0x24a374)
using ALUpdaterDestroyFn = void (*)(void* obj);
inline ALUpdaterDestroyFn s_destroy = nullptr;
// The screen vtbl[0](screen) init fallback (0x19866e..74 / 0x19862c..32)
using ScreenInitFn = void (*)(void* screen);
inline ScreenInitFn s_screenInit = nullptr;
inline void bindScreenInit(ScreenInitFn f) { s_screenInit = f; }

// ── Global-data seams (bindable slot pointers) ────────────────────────────
inline void**    p_defaultScreen = nullptr;  // 0x737ab4
// 0x733458 holds a no-arg function pointer, called as `ldr r3, [0x733458];
// blx r3`.
using YieldFn = void (*)();
inline YieldFn*   p_yieldFn       = nullptr;  // 0x733458
inline uint8_t*   p_termFlag      = nullptr;  // 0x72edc9

}  // namespace dispbg_detail

// ── DispBG (0x19850d) — the byte-exact port ───────────────────────────────
inline void impl_DispBG(uint32_t param_1) {
    namespace d = dispbg_detail;

    // 0019851a: bl SetSpriteBG(param_1) — r7
    void* setResult = d::s_setSpriteBG ? d::s_setSpriteBG(param_1) : nullptr;

    // 0019851e: ldr r4, [0x737ab4] — r4 = DefaultScreen (held through the
    // CreateIn call; r4 is unmodified on every CreateIn path, so the
    // CreateIn 5th arg is always this value).
    void* screen = d::p_defaultScreen ? *d::p_defaultScreen : nullptr;

    // 00198526: str r3, [sp,#8] — the handle slot = 0
    uint32_t handle = 0;

    // screen->+0x128 (ldr r3, [r4, #0x128])
    auto readSub = [](void* sc) -> void* {
        return *reinterpret_cast<void**>(static_cast<char*>(sc) + 0x128);
    };

    // 00198528..34: the sub check; 0019866e..7c: the vtbl[0] init fallback
    // (after a failed init the CreateIn null path is taken, but r4 still
    // holds the NON-NULL screen — the 5th arg below is `screen` regardless).
    if (screen != nullptr) {
        void* sub = readSub(screen);
        if (sub == nullptr) {
            // 0019866e/70/72/74: ldr r3,[r4,#0]; mov r0,r4; ldr r3,[r3,#0];
            // blx r3
            if (d::s_screenInit) d::s_screenInit(screen);
            // 00198676/7a/7c: re-read (bne -> the main path)
            sub = readSub(screen);
        }
    }

    // The 4th-arg block (sp+0x10): block[0] = 0x1000; block[1] is stale
    // stack in the original (never read by the callee) — zeroed for
    // determinism. (The original's dead [sp+0] scratch stores are omitted
    // — see the header's decode facts.)
    uint32_t block[2] = {0x1000, 0};

    // 0019853a..56 / 00198680..9e: bl ALFadeImp::CreateIn
    //   (0x7312cc, 1, 0x3c, block, r4=screen)
    void* fadeIn = d::s_alFadeCreateIn
        ? d::s_alFadeCreateIn(reinterpret_cast<void*>(0x7312cc), 1, 0x3c,
                              block, screen)
        : nullptr;

    // 0019855a..64 / 00198620..28: the GetHandle fixup — handle =
    // fadeIn->+0x90; if 0: GetHandle + re-store. (Hardening: the original
    // faults on a null fadeIn; the unbound-seam case skips the fixup.)
    if (fadeIn) {
        int32_t* h90 =
            reinterpret_cast<int32_t*>(static_cast<char*>(fadeIn) + 0x90);
        int32_t h = *h90;
        if (h == 0) {
            h = d::s_getHandle ? d::s_getHandle(fadeIn) : 0;
            *h90 = h;
        }
        handle = static_cast<uint32_t>(h);
    }

    // 0019857a..a2: wait loop 1 (entry skips the first yield; the flag is
    // re-read EVERY pass, including the terminating one — it is the
    // countdown's entry condition).
    int32_t staleFlag = 0;
    for (;;) {
        // 00198582/84: mov r0, r6; bl ALFade::IsTerminated
        const bool term =
            d::s_isTerminated ? d::s_isTerminated(&handle) : true;
        // 00198588: ldrb r2, [0x72edc9]
        staleFlag = d::p_termFlag ? *d::p_termFlag : 0;
        // 0019858a/8c: cmp r0, #0; beq loop
        if (term) break;
        // 0019857c: cbnz r2, exit
        if (staleFlag) break;
        // 0019857e/80: ldr r3, [0x733458]; blx r3
        if (d::p_yieldFn && *d::p_yieldFn) (*d::p_yieldFn)();
    }

    // 0019858e..a8: the 0xf0 settle countdown (skipped when the flag at
    // loop exit was non-zero): yield(); i--; (i==0 -> done); (flag -> break)
    if (staleFlag == 0) {
        int32_t i = 0xf0;
        for (;;) {
            if (d::p_yieldFn && *d::p_yieldFn) (*d::p_yieldFn)();
            --i;
            if (i == 0) break;
            if (d::p_termFlag && *d::p_termFlag) break;
        }
    }

    // 001985aa: ldr r4, [0x737ab4] — DefaultScreen RE-READ
    screen = d::p_defaultScreen ? *d::p_defaultScreen : nullptr;
    // 001985b0: str r3, [sp,#8] — handle slot RESET to 0
    handle = 0;
    // 001985b2..bc: the sub check; 0019862c..3a: the vtbl[0] init fallback
    if (screen != nullptr) {
        void* sub = readSub(screen);
        if (sub == nullptr) {
            if (d::s_screenInit) d::s_screenInit(screen);
            sub = readSub(screen);
        }
    }

    // 001985d4 / 00198652: block[0] = 0x1000 (re-store)
    block[0] = 0x1000;
    // 001985d6 / 00198654: bl ALFadeImp::CreateOut
    //   (0x7312cc, 1, 0x3c, block, r4=0x1000) — the 5th arg is the literal
    //   0x1000 on BOTH paths (0x1985c6 / 0x198646), the original's quirk.
    void* fadeOut = d::s_alFadeCreateOut
        ? d::s_alFadeCreateOut(reinterpret_cast<void*>(0x7312cc), 1, 0x3c,
                               block, reinterpret_cast<void*>(0x1000))
        : nullptr;

    // 001985da..e2 / 00198614..1c: the GetHandle fixup (same shape)
    if (fadeOut) {
        int32_t* h90 =
            reinterpret_cast<int32_t*>(static_cast<char*>(fadeOut) + 0x90);
        int32_t h = *h90;
        if (h == 0) {
            h = d::s_getHandle ? d::s_getHandle(fadeOut) : 0;
            *h90 = h;
        }
        handle = static_cast<uint32_t>(h);
    }

    // 001985ec..f6: wait loop 2 — the same shape as loop 1 (entry skips the
    // first yield; the flag check sits AFTER the termination check, so the
    // terminating pass reads no flag).
    for (;;) {
        // 001985f6/f8: mov r0, r6; bl ALFade::IsTerminated
        const bool term =
            d::s_isTerminated ? d::s_isTerminated(&handle) : true;
        if (term) break;
        // 001985ee/f0: ldrb r3, [0x72edc9]; cbnz r3, exit
        const int32_t f = d::p_termFlag ? *d::p_termFlag : 0;
        if (f) break;
        // 001985f2/f4: ldr r3, [0x733458]; blx r3
        if (d::p_yieldFn && *d::p_yieldFn) (*d::p_yieldFn)();
    }

    // 00198600..0a: the teardown — obj = [setResult+4]; keep = *([obj+0x38]
    // + 0x824); if keep == 0: Destroy(obj). (Hardening: the original faults
    // on a null result/obj/mid; the port skips instead.)
    if (setResult) {
        void* obj = *reinterpret_cast<void**>(static_cast<char*>(setResult) + 4);
        if (obj) {
            void* mid = *reinterpret_cast<void**>(static_cast<char*>(obj) + 0x38);
            if (mid) {
                const int32_t keep =
                    *reinterpret_cast<int32_t*>(static_cast<char*>(mid) + 0x824);
                if (keep == 0) {
                    if (d::s_destroy) d::s_destroy(obj);
                }
            }
        }
    }
}

}  // namespace dgf
