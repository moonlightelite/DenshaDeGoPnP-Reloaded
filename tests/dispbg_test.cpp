// Locks the DispBG (0x19850d) port against the disassembly.
//
// DispBG is the background-window driver (154 instructions,
// 0x19850c-0x1986b9): SetSpriteBG(param_1) -> r7; read DefaultScreen
// (0x737ab4) into r4; the sub-object check at screen+0x128 with a vtbl[0]
// init fallback; ALFadeImp::CreateIn(0x7312cc, 1, 0x3c, block, r4=screen)
// with the GetHandle fixup (fadeIn+0x90 == 0 -> GetHandle + re-store);
// wait loop 1 (IsTerminated first, then the 0x72edc9 flag re-read every
// pass, then (*ALYield_)(0x733458)); a 0xf0 yield settle countdown (skipped
// if the flag was non-zero at loop exit); DefaultScreen RE-READ, handle
// slot reset, sub re-check + init fallback, ALFadeImp::CreateOut(0x7312cc,
// 1, 0x3c, block, 0x1000) — the 5th arg is the literal 0x1000 on BOTH
// paths (an original quirk locked here); the same GetHandle fixup; wait
// loop 2 (same shape); and the teardown obj=[r7+4], keep=*([obj+0x38]+
// 0x824), keep==0 -> Destroy(obj).
//
// The exact operation sequence locked per scenario (op kind, args, counts):
//
// PHASE 1 (happy: sub non-null, flag 0, fadeIn handle 0, fadeOut handle
// pre-set, keep 0; IsTerminated false twice then true):
//   SETBG(param)  CREATEIN(screen)  GETHANDLE(fadeIn)
//   ISTERM  YIELD  ISTERM  YIELD  ISTERM
//   YIELD x240 (the settle countdown)
//   CREATEOUT(0x1000)  ISTERM  DESTROY(obj)            (251 ops)
//
// PHASE 2 (screen null; IsTerminated true at once; fadeOut handle 0;
// keep 1):
//   SETBG  CREATEIN(0)  ISTERM  YIELD x240  CREATEOUT(0x1000)
//   GETHANDLE(fadeOut)  ISTERM                             (246 ops)
//
// PHASE 3 (sub 0, init SETS sub, flag 1 — breaks the loops, skips the
// countdown; init then NOT repeated in phase 2 because sub is set):
//   SETBG  INIT  CREATEIN(screen)  ISTERM  CREATEOUT(0x1000)  ISTERM
//                                                                (6 ops)
//
// PHASE 4 (sub 0, init FAILS to set sub — the null CreateIn path, but the
// 5th arg is the NON-NULL screen, r4 unchanged; IsTerminated true at once):
//   SETBG  INIT  CREATEIN(screen)  ISTERM  YIELD x240  CREATEOUT(0x1000)
//   INIT  ISTERM                                         (247 ops)
//
// PHASE 5 (everything unbound: no ops, no crash, no fixture mutation).
//
// Decode traps locked: the CreateIn 5th arg is r4 (DefaultScreen, even on
// the failed-init path — the decompiler's `*(iVar4+4)` is a misread of the
// dead [sp+0] scratch stores); the CreateOut 5th arg is 0x1000 on both
// paths; block[0] = 0x1000 at both create calls; the IsTerminated slot
// pointer is stable (the address of the local handle word) across all
// polls; the flag is re-read on every loop-1 pass (the countdown's entry
// condition) but NOT on loop 2's terminating pass.
#include "graphics/dispbg.h"
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace dgf;

static int failures = 0;
#define CHECK(cond, msg) \
    do { \
        if (!(cond)) { \
            std::printf("FAIL(%d): %s\n", __LINE__, msg); \
            failures++; \
        } \
    } while (0)

// ── The recording op log ───────────────────────────────────────────────────
enum OpKind {
    OP_NONE = 0,
    OP_SETBG,      // i1 = param
    OP_CREATEIN,   // p = 5th arg, p2 = colour, i1 = b, i2 = frames, block0
    OP_CREATEOUT,  // same shape
    OP_GETHANDLE,  // p = obj
    OP_ISTERMINATED, // p = the handle-slot pointer
    OP_YIELD,
    OP_INIT,       // p = screen
    OP_DESTROY     // p = obj
};
struct Op {
    int kind;
    void* p;
    void* p2;
    const void* block;
    int32_t i1;
    int32_t i2;
    uint32_t block0;
};
static Op g_ops[1024];
static int g_opsN = 0;
static void logOp(Op op) { g_ops[g_opsN++] = op; }

// ── Fixtures ───────────────────────────────────────────────────────────────
// The screen (the sub-object slot at byte +0x128; void* array, element
// 0x128/sizeof(void*) — the code dereferences the byte offset, host width).
static void* g_screen[0x12c / sizeof(void*) + 1];
static uint32_t g_subObj[16];
static void* g_screenSlot = reinterpret_cast<void*>(g_screen);
// The fade objects (the GetHandle cache word at +0x90 == word 36).
static uint32_t g_fadeIn[0x94 / 4 + 1];
static uint32_t g_fadeOut[0x94 / 4 + 1];
// The SetSpriteBG result: a 64-bit pointer at byte +4 (the original's
// [r7+4] word read, widened to the host pointer width); obj: [0x38] = mid;
// mid: [0x824] = the keep word.
static char g_setResult[64];
static void* g_obj[0x40 / sizeof(void*)];
static uint32_t g_mid[0x824 / 4 + 1];

static void* g_createInRet = reinterpret_cast<void*>(g_fadeIn);
static void* g_createOutRet = reinterpret_cast<void*>(g_fadeOut);
static int32_t g_getHandleRet = 0x12345678;
static int g_termAfter = 0;   // IsTerminated returns false this many times
static int g_termCalls = 0;
static uint8_t g_termFlag = 0;
static dispbg_detail::YieldFn g_yieldSlot = nullptr;
static bool g_initSetsSub = true;

static void resetAll() {
    g_opsN = 0;
    g_termCalls = 0;
    for (int i = 0; i < (int)(sizeof(g_screen) / sizeof(g_screen[0])); i++) g_screen[i] = nullptr;
    g_fadeIn[36] = 0;
    g_fadeOut[36] = 0;
    g_obj[0x38 / sizeof(void*)] = (void*)g_mid;
    g_mid[0x824 / 4] = 0;
    std::memset(g_setResult, 0, sizeof(g_setResult));
    *reinterpret_cast<void**>(g_setResult + 4) = g_obj;
    g_screenSlot = reinterpret_cast<void*>(g_screen);
}

// ── The seam fixtures (all recording) ──────────────────────────────────────
static void* f_setSpriteBG(uint32_t v) {
    Op op = {};
    op.kind = OP_SETBG;
    op.i1 = (int32_t)v;
    logOp(op);
    return reinterpret_cast<void*>(g_setResult);
}
static void* f_createIn(void* colour, int32_t b, uint32_t frames,
                        void* block, void* screen) {
    Op op = {};
    op.kind = OP_CREATEIN;
    op.p = screen;
    op.p2 = colour;
    op.block = block;
    op.i1 = b;
    op.i2 = (int32_t)frames;
    op.block0 = block ? *reinterpret_cast<uint32_t*>(block) : 0;
    logOp(op);
    return g_createInRet;
}
static void* f_createOut(void* colour, int32_t b, uint32_t frames,
                         void* block, void* screen) {
    Op op = {};
    op.kind = OP_CREATEOUT;
    op.p = screen;
    op.p2 = colour;
    op.block = block;
    op.i1 = b;
    op.i2 = (int32_t)frames;
    op.block0 = block ? *reinterpret_cast<uint32_t*>(block) : 0;
    logOp(op);
    return g_createOutRet;
}
static int32_t f_getHandle(void* obj) {
    Op op = {};
    op.kind = OP_GETHANDLE;
    op.p = obj;
    logOp(op);
    return g_getHandleRet;
}
static bool f_isTerminated(void* slot) {
    Op op = {};
    op.kind = OP_ISTERMINATED;
    op.p = slot;
    logOp(op);
    g_termCalls++;
    return g_termCalls > g_termAfter;
}
static void f_yield() {
    Op op = {};
    op.kind = OP_YIELD;
    logOp(op);
}
static void f_screenInit(void* screen) {
    Op op = {};
    op.kind = OP_INIT;
    op.p = screen;
    logOp(op);
    if (g_initSetsSub) g_screen[0x128 / sizeof(void*)] = (void*)g_subObj;
}
static void f_destroy(void* obj) {
    Op op = {};
    op.kind = OP_DESTROY;
    op.p = obj;
    logOp(op);
}

static void bindAll() {
    namespace d = dispbg_detail;
    d::s_setSpriteBG = f_setSpriteBG;
    d::s_alFadeCreateIn = f_createIn;
    d::s_alFadeCreateOut = f_createOut;
    d::s_getHandle = f_getHandle;
    d::s_isTerminated = f_isTerminated;
    d::s_screenInit = f_screenInit;
    d::s_destroy = f_destroy;
    d::p_defaultScreen = &g_screenSlot;
    d::p_yieldFn = &g_yieldSlot;
    d::p_termFlag = &g_termFlag;
}
static void unbindAll() {
    namespace d = dispbg_detail;
    d::s_setSpriteBG = nullptr;
    d::s_alFadeCreateIn = nullptr;
    d::s_alFadeCreateOut = nullptr;
    d::s_getHandle = nullptr;
    d::s_isTerminated = nullptr;
    d::s_screenInit = nullptr;
    d::s_destroy = nullptr;
    d::p_defaultScreen = nullptr;
    d::p_yieldFn = nullptr;
    d::p_termFlag = nullptr;
}

static void expectOp(int idx, int kind, const char* what) {
    CHECK(g_opsN > idx && g_ops[idx].kind == kind, what);
}
// Count the ops of `kind` at indices [from, from+n).
static int countKind(int kind, int from, int n) {
    int c = 0;
    for (int i = from; i < from + n && i < g_opsN; i++)
        if (g_ops[i].kind == kind) c++;
    return c;
}

int main() {
    bindAll();

    // ── PHASE 1: the happy path ───────────────────────────────────────────
    resetAll();
    g_screen[0x128 / sizeof(void*)] = (void*)g_subObj;  // sub non-null
    g_fadeIn[36] = 0;          // -> GetHandle
    g_getHandleRet = 0x12345678;
    g_fadeOut[36] = 0x5678;    // pre-set -> no GetHandle
    g_mid[0x824 / 4] = 0;      // keep 0 -> Destroy
    g_termAfter = 2;           // IsTerm false, false, true...
    g_termFlag = 0;
    g_yieldSlot = f_yield;
    impl_DispBG(0xABCD);

    CHECK(g_opsN == 251, "phase1: 251 ops");
    expectOp(0, OP_SETBG, "phase1 op0 SETBG");
    expectOp(1, OP_CREATEIN, "phase1 op1 CREATEIN");
    expectOp(2, OP_GETHANDLE, "phase1 op2 GETHANDLE");
    expectOp(3, OP_ISTERMINATED, "phase1 op3 ISTERM");
    expectOp(4, OP_YIELD, "phase1 op4 YIELD");
    expectOp(5, OP_ISTERMINATED, "phase1 op5 ISTERM");
    expectOp(6, OP_YIELD, "phase1 op6 YIELD");
    expectOp(7, OP_ISTERMINATED, "phase1 op7 ISTERM (terminating)");
    expectOp(248, OP_CREATEOUT, "phase1 op248 CREATEOUT");
    expectOp(249, OP_ISTERMINATED, "phase1 op249 ISTERM (loop2)");
    expectOp(250, OP_DESTROY, "phase1 op250 DESTROY");
    if (g_opsN == 251) {
        CHECK(g_ops[0].i1 == 0xABCD, "phase1 SETBG param");
        CHECK(g_ops[1].p == reinterpret_cast<void*>(g_screen),
              "phase1 CREATEIN 5th arg = screen");
        CHECK(g_ops[1].p2 == reinterpret_cast<void*>(0x7312cc),
              "phase1 CREATEIN colour 0x7312cc");
        CHECK(g_ops[1].i1 == 1 && g_ops[1].i2 == 0x3c,
              "phase1 CREATEIN (1, 0x3c)");
        CHECK(g_ops[1].block != nullptr && g_ops[1].block0 == 0x1000,
              "phase1 CREATEIN block[0] = 0x1000");
        CHECK(g_ops[2].p == reinterpret_cast<void*>(g_fadeIn),
              "phase1 GETHANDLE(fadeIn)");
        CHECK(g_fadeIn[36] == 0x12345678, "phase1 handle re-stored");
        // The countdown: 240 yields between op7 and op248.
        CHECK(countKind(OP_YIELD, 8, 240) == 240,
              "phase1 240 countdown yields");
        CHECK(g_ops[248].p == reinterpret_cast<void*>(0x1000),
              "phase1 CREATEOUT 5th arg = 0x1000 (the quirk)");
        CHECK(g_ops[248].p2 == reinterpret_cast<void*>(0x7312cc),
              "phase1 CREATEOUT colour");
        CHECK(g_ops[248].block != nullptr && g_ops[248].block0 == 0x1000,
              "phase1 CREATEOUT block[0] = 0x1000");
        CHECK(g_ops[250].p == reinterpret_cast<void*>(g_obj),
              "phase1 DESTROY(obj)");
        // The slot pointer is stable across all 4 polls.
        void* slot = g_ops[3].p;
        CHECK(slot != nullptr && slot == g_ops[5].p &&
                  slot == g_ops[7].p && slot == g_ops[249].p,
              "phase1 stable IsTerminated slot pointer");
    }

    // ── PHASE 2: screen null ──────────────────────────────────────────────
    resetAll();
    g_screenSlot = nullptr;  // DefaultScreen == 0
    g_fadeIn[36] = 0x99;     // pre-set -> no GetHandle
    g_fadeOut[36] = 0;       // -> GetHandle
    g_getHandleRet = 0x42;
    g_mid[0x824 / 4] = 1;    // keep 1 -> NO Destroy
    g_termAfter = 0;         // IsTerm true at once (both loops)
    g_termFlag = 0;
    g_yieldSlot = f_yield;
    impl_DispBG(0x11);

    CHECK(g_opsN == 246, "phase2: 246 ops");
    expectOp(0, OP_SETBG, "phase2 op0 SETBG");
    expectOp(1, OP_CREATEIN, "phase2 op1 CREATEIN");
    expectOp(2, OP_ISTERMINATED, "phase2 op2 ISTERM");
    expectOp(243, OP_CREATEOUT, "phase2 op243 CREATEOUT");
    expectOp(244, OP_GETHANDLE, "phase2 op244 GETHANDLE(fadeOut)");
    expectOp(245, OP_ISTERMINATED, "phase2 op245 ISTERM (loop2)");
    if (g_opsN == 246) {
        CHECK(g_ops[1].p == nullptr, "phase2 CREATEIN 5th arg = 0 (screen)");
        CHECK(g_ops[243].p == reinterpret_cast<void*>(0x1000),
              "phase2 CREATEOUT 5th arg = 0x1000");
        CHECK(countKind(OP_YIELD, 3, 240) == 240, "phase2 240 countdown yields");
        CHECK(g_ops[244].p == reinterpret_cast<void*>(g_fadeOut),
              "phase2 GETHANDLE(fadeOut)");
        CHECK(g_fadeOut[36] == 0x42, "phase2 fadeOut handle re-stored");
        CHECK(countKind(OP_INIT, 0, 246) == 0, "phase2 no INIT");
        CHECK(countKind(OP_DESTROY, 0, 246) == 0, "phase2 no DESTROY (keep=1)");
    }

    // ── PHASE 3: sub 0, init SETS sub, flag 1 ─────────────────────────────
    resetAll();
    g_screen[0x128 / sizeof(void*)] = nullptr;  // sub null
    g_initSetsSub = true;
    g_fadeIn[36] = 0x11;
    g_fadeOut[36] = 0x22;
    g_mid[0x824 / 4] = 1;    // keep 1 -> NO Destroy (phase3 stays 6 ops)
    g_termAfter = 1000;       // IsTerm never terminates...
    g_termFlag = 1;           // ...the flag breaks both loops
    g_yieldSlot = f_yield;
    impl_DispBG(0x22);

    CHECK(g_opsN == 6, "phase3: 6 ops");
    expectOp(0, OP_SETBG, "phase3 op0 SETBG");
    expectOp(1, OP_INIT, "phase3 op1 INIT");
    expectOp(2, OP_CREATEIN, "phase3 op2 CREATEIN");
    expectOp(3, OP_ISTERMINATED, "phase3 op3 ISTERM");
    expectOp(4, OP_CREATEOUT, "phase3 op4 CREATEOUT");
    expectOp(5, OP_ISTERMINATED, "phase3 op5 ISTERM (loop2)");
    if (g_opsN == 6) {
        CHECK(g_ops[1].p == reinterpret_cast<void*>(g_screen), "phase3 INIT(screen)");
        CHECK(g_ops[2].p == reinterpret_cast<void*>(g_screen),
              "phase3 CREATEIN 5th arg = screen (init set sub)");
        CHECK(countKind(OP_YIELD, 0, 6) == 0, "phase3 zero yields (flag)");
        CHECK(countKind(OP_INIT, 0, 6) == 1,
              "phase3 INIT once (sub set -> phase2 re-check skips it)");
    }

    // ── PHASE 4: sub 0, init FAILS — null CreateIn path, 5th arg NON-NULL ─
    resetAll();
    g_screen[0x128 / sizeof(void*)] = nullptr;  // sub null
    g_initSetsSub = false;    // init does not set it
    g_fadeIn[36] = 0x33;
    g_fadeOut[36] = 0x44;
    g_mid[0x824 / 4] = 0;    // keep 0 -> Destroy (locked)
    g_termAfter = 0;          // IsTerm true at once
    g_termFlag = 0;
    g_yieldSlot = f_yield;
    impl_DispBG(0x33);

    CHECK(g_opsN == 248, "phase4: 248 ops");
    expectOp(0, OP_SETBG, "phase4 op0 SETBG");
    expectOp(1, OP_INIT, "phase4 op1 INIT");
    expectOp(2, OP_CREATEIN, "phase4 op2 CREATEIN (null path)");
    expectOp(3, OP_ISTERMINATED, "phase4 op3 ISTERM");
    expectOp(245, OP_CREATEOUT, "phase4 op245 CREATEOUT");
    expectOp(244, OP_INIT, "phase4 op244 INIT (phase2 re-check, sub still 0)");
    expectOp(246, OP_ISTERMINATED, "phase4 op246 ISTERM (loop2)");
    expectOp(247, OP_DESTROY, "phase4 op247 DESTROY");
    if (g_opsN == 248) {
        CHECK(g_ops[2].p == reinterpret_cast<void*>(g_screen),
              "phase4 CREATEIN 5th arg = screen (NON-NULL; r4 unchanged)");
        CHECK(g_ops[2].block0 == 0x1000, "phase4 null-path block[0] = 0x1000");
        CHECK(countKind(OP_YIELD, 4, 240) == 240, "phase4 240 countdown yields");
        CHECK(countKind(OP_INIT, 0, 248) == 2, "phase4 INIT twice");
        CHECK(g_ops[247].p == reinterpret_cast<void*>(g_obj),
              "phase4 DESTROY(obj)");
    }

    // ── PHASE 5: everything unbound — no ops, no crash, no mutation ───────
    unbindAll();
    resetAll();
    g_fadeIn[36] = 0x99;
    g_mid[0x824 / 4] = 0x99;
    impl_DispBG(0x55);
    CHECK(g_opsN == 0, "phase5: zero ops (all seams unbound)");
    CHECK(g_fadeIn[36] == 0x99, "phase5: fadeIn untouched");
    CHECK(g_mid[0x824 / 4] == 0x99, "phase5: keep word untouched");
    bindAll();

    if (failures == 0) std::printf("all dispbg tests passed\n");
    return failures;
}
