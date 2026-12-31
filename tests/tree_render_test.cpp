// tree_render_test.cpp — lock test for the trRil tree-family renderers
// (src/graphics/tree_render.h): the byte-exact ports of the original ARM
// game's (Ghidra program `dgf`)
//   * TreeComRend        @ 0x1ffee4 (222 insns) - the shared tree-command
//     interpreter (16 commands: SUBTREE / END / STOP / the t.xyz + rotY/X/Z
//     setters (direct + animation) / RENDER).
//   * trRilSetRendWindow @ 0x205d94 (31 insns)  - the render-window table
//     setter (win0, win1, win3, win2, win4, win8, win8 - the original reuses
//     the r1=8 register for the last call).
//   * trRilRendOkiTree / trRilRendOkiTreeEX / trRilRendOkiChild - the
//     `bx lr` no-op stubs (0x1ef048 / 0x1ef044 / 0x1ef04c).
//
// The interpreter walks an 8-byte TREE_COMMAND chain (int16 cmd, int16 idx,
// float val); each TreeComRend invocation keeps its OWN t/rot state (zeroed
// at entry) - only the parent matrix crosses a SUBTREE recursion. RENDER
// builds m = parent * T(t) * (RotY * RotX * RotZ) (the exact 8-call L0
// sequence), culls via the PdbCheckBound seam, and emits via the already-
// ported pdbRendModel (the tdb_render.h Db2Command queue) with
// sisFlag=1 (sub-windows [2]/[4]/[8], DB2_SIS) and texHead=null (the no-
// texture core).
//
// The DAT (ptr,size) pairs + command chains carry 32-bit pointers that the
// emitter dereferences, so the test data is allocated below 4 GB (tests/low4gb_fixture.h lowAlloc) to round-trip through uint32_t on a 64-bit host.
//
// The float wrap constants below are INDEPENDENT copies of the literal-pool
// values (Ghidra MLIL: s19/s20/s21 loaded at 0x1ffef0/0x1fff1e/0x20006e):
//   s19 = 0xc0490fdb (~ -pi)  s20 = 0x40c90fdb (~ +2pi)  s21 = 0x3c8efa36
// If the port's constants drift, the wrap tests fail.

#include "../src/graphics/tree_render.h"
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "low4gb_fixture.h"

using namespace dgf::gfx;

static int g_fails = 0;
static void check(bool cond, const char* fmt, ...) {
    if (cond) return;
    va_list ap;
    va_start(ap, fmt);
    std::fprintf(stderr, "FAIL: ");
    std::vfprintf(stderr, fmt, ap);
    std::fprintf(stderr, "\n");
    va_end(ap);
    ++g_fails;
}

// The test's independent copies of the literal-pool constants.
static float bitsToFloat(uint32_t b) {
    float f;
    std::memcpy(&f, &b, sizeof(f));
    return f;
}
static const float NEGPI = bitsToFloat(0xc0490fdbu);   // s19
static const float TWOPI = bitsToFloat(0x40c90fdbu);   // s20
static const float DEG2RAD = bitsToFloat(0x3c8efa36u); // s21

// The reference matrix build - the original SUBTREE/RENDER 8-call L0
// sequence (0x20011a / 0x1fff74): Unit; RotZ; RotX; RotY; T=Unit+
// SetTranslation(t); m = T*m; m = parent*m. i.e. m = parent * T(t) *
// (RotY * RotX * RotZ). The L0 ops are themselves locked by the math tests;
// this locks the tree emitter's ORDER + state against them.
static void refBuildMatrix(ALMatrix& m, const ALMatrix& parent,
                           const ALVector& t, float rotY, float rotX,
                           float rotZ) {
    sceVu0UnitMatrix(m);
    sceVu0RotMatrixZ(rotZ, m, m);
    sceVu0RotMatrixX(rotX, m, m);
    sceVu0RotMatrixY(rotY, m, m);
    ALMatrix tm;
    sceVu0UnitMatrix(tm);
    setTranslation34(tm, t);
    sceVu0MulMatrix(m, tm, m);      // m = T * m
    sceVu0MulMatrix(m, parent, m);  // m = parent * m
}

static bool matEq(const ALMatrix& a, const ALMatrix& b) {
    return std::memcmp(a.m, b.m, sizeof(a.m)) == 0;
}

// One TREE_COMMAND record (8 bytes): int16 cmd +0, int16 idx +2, float val
// +4.
struct CmdRecord {
    uint8_t b[8];
};
static CmdRecord* writeCmd(CmdRecord* p, uint16_t cmd, uint16_t idx = 0,
                           float val = 0.0f) {
    std::memcpy(p->b, &cmd, 2);
    std::memcpy(p->b + 2, &idx, 2);
    std::memcpy(p->b + 4, &val, sizeof(val));
    return p + 1;
}
struct DatContainer {
    uint8_t header[8];
    Db2Pair pairs[8];
};
static void datInit(DatContainer* t) {
    std::memset(t, 0, sizeof(*t));
    t->header[0] = 'd'; t->header[1] = 'A'; t->header[2] = 'T'; t->header[3] = 0;
}

// The 32-bit pointer value of p; aborts when the address does not fit 32 bits (the fixtures are
// lowAlloc() memory, tests/low4gb_fixture.h).
using lowfx::u32;

// ── Seam recorders (the PdbCheckBound / WgpGetWin0 / WgpGetWin seams) ─────
static uint32_t g_win0Ret = 0x5A00u;      // what the WgpGetWin0 seam returns
static uint32_t g_getWin0Group = 0;       // the group token it was given
static int g_cullCalls = 0;
static uint32_t g_cullWin0 = 0;
static ALMatrix g_cullM{};
static uint32_t g_cullDatHead = 0;
static int g_cullRet = 0;                 // the cull result (>= 0 renders)

static uint32_t seamWgpGetWin0(uint32_t g) {
    g_getWin0Group = g;
    return g_win0Ret;
}
static int seamPdbCheckBound(uint32_t win0, const ALMatrix& m,
                             const void* datHead) {
    ++g_cullCalls;
    g_cullWin0 = win0;
    g_cullM = m;
    g_cullDatHead = u32(datHead);
    return g_cullRet;
}

// Case 14's window-getter recorder.
struct SetWinSeam {
    uint32_t wins[16];
    uint32_t groups[8];
    int idxs[8];
    int calls;
};
static SetWinSeam g_setSeam;
static uint32_t setSeamWgpGetWin0(uint32_t g) {
    g_setSeam.groups[g_setSeam.calls] = g;
    g_setSeam.idxs[g_setSeam.calls] = 0;
    ++g_setSeam.calls;
    return g_setSeam.wins[0];
}
static uint32_t setSeamWgpGetWin(uint32_t g, int i) {
    g_setSeam.groups[g_setSeam.calls] = g;
    g_setSeam.idxs[g_setSeam.calls] = i;
    ++g_setSeam.calls;
    return g_setSeam.wins[i];
}
static void resetSeams() {
    g_getWin0Group = 0;
    g_cullCalls = 0;
    g_cullWin0 = 0;
    g_cullM = ALMatrix{};
    g_cullDatHead = 0;
    g_cullRet = 0;
}

int main() {
    const size_t REGION = 0x20000;
    uint8_t* region = static_cast<uint8_t*>(lowfx::lowAlloc(REGION));  // below 4 GB on every host

    // Layout within the region:
    //   [0x00000, 0x00400): rawData (4 passes x 0x100)
    //   [0x01000, 0x01100): passTable
    //   [0x01100, 0x01200): modelTable (pairs[2] -> passTable)
    //   [0x01200, 0x02000): the per-idx cull DAT heads (0x10 each)
    //   [0x02000, 0x02100): mapAnimModDatTag (pairs[idx].ptr = cull head idx)
    //   [0x04000, 0x06000): command chains
    auto rawBase = [&](int pass) -> uint8_t* { return region + pass * 0x100; };
    std::memset(region, 0xAB, 0x400);  // the rawData
    // Header bytes driving the no-texture core's header size:
    //   pass 1: b0=2 even, b1=1 -> (6+17)&0xff0 + 0x80 = 0x90
    //   pass 2: b0=3 odd,  b1=2 -> (12+17)&0xff0      = 0x10
    //   pass 3: b0=0 even, b1=5 -> (30+17)&0xff0 + 0x80 = 0xa0
    rawBase(1)[0] = 0x02; rawBase(1)[1] = 0x01;
    rawBase(2)[0] = 0x03; rawBase(2)[1] = 0x02;
    rawBase(3)[0] = 0x00; rawBase(3)[1] = 0x05;

    DatContainer* passTable = reinterpret_cast<DatContainer*>(region + 0x1000);
    datInit(passTable);
    passTable->pairs[0] = {0, 0};
    for (int pass = 1; pass <= 3; ++pass)
        passTable->pairs[pass] = {u32(rawBase(pass)), 0x40};

    DatContainer* modelTable = reinterpret_cast<DatContainer*>(region + 0x1100);
    datInit(modelTable);
    modelTable->pairs[2] = {u32(passTable), 0x100};  // RENDER idx = 2

    auto cullHead = [&](int idx) -> uint8_t* {
        return region + 0x1200 + idx * 0x10;
    };
    // BARE (ptr,size) array - the original's RENDER reads *(tag + idx*8)
    // DIRECTLY from the _MapAnimModDatTag value (0x1fffce..0x1fffd2: ldr
    // r3,[r12]; ldr r11,[r3,r10,lsl#3]) with NO DAT header skip (contrast
    // pdbRendModel's datGetTag on the model table).
    Db2Pair* animModTag = reinterpret_cast<Db2Pair*>(region + 0x2000);
    for (int idx = 0; idx < 8; ++idx)
        animModTag[idx] = {u32(cullHead(idx)), 0x10};

    // A window group with distinct sub-window tokens.
    static uint32_t winArray[16];
    for (int i = 0; i < 16; ++i) winArray[i] = 0x100 + i;

    // The interpreter state (the TreeComRenderState seam).
    const uint32_t GROUP = 0x77AAu;
    TreeComRenderState st;
    st.mapAnimModDatTag = animModTag;
    st.mapAnimModDatHead = modelTable;
    st.sectionTextureDatHead = nullptr;  // the no-texture core
    st.hWinGroup = GROUP;
    st.winArray = winArray;
    st.wgpGetWin0 = seamWgpGetWin0;
    st.pdbCheckBound = seamPdbCheckBound;

    // A non-trivial parent: RotY(0.37) with translation (7, 8, 9).
    ALMatrix parent;
    sceVu0UnitMatrix(parent);
    sceVu0RotMatrixY(0.37f, parent, parent);
    setTranslation34(parent, ALVector{7.0f, 8.0f, 9.0f});
    ALMatrix ident;
    sceVu0UnitMatrix(ident);

    auto chainAt = [&](size_t off) -> CmdRecord* {
        return reinterpret_cast<CmdRecord*>(region + off);
    };

    // ── Case 1: the initial-null guard (0x1ffef0). ─────────────────────────
    resetSeams();
    clearDb2Commands();
    check(TreeComRend(parent, 0, nullptr, st) == 0, "1: null cmd -> 0");
    check(g_cullCalls == 0, "1: no cull (got %d)", g_cullCalls);
    check(db2CommandCount() == 0, "1: no emit");

    // ── Case 2: END (cmd 2, 0x20010c) -> returns cmd + 8. ──────────────────
    {
        CmdRecord* c = chainAt(0x4000);
        writeCmd(c, 2);
        check(TreeComRend(parent, u32(c), nullptr, st) == u32(c) + 8,
              "2: END returns cmd+8");
    }

    // ── Case 3: STOP (cmd 3, 0x1fff68) -> returns 0. ───────────────────────
    {
        CmdRecord* c = chainAt(0x4100);
        writeCmd(c, 3);
        check(TreeComRend(parent, u32(c), nullptr, st) == 0, "3: STOP -> 0");
    }

    // ── Case 4: out-of-range commands are skipped (8-byte advance). ────────
    {
        CmdRecord* c = chainAt(0x4200);
        writeCmd(c, 17);      // out of range -> skip
        writeCmd(c + 1, 0);   // cmd field 0 is ALSO out of range (1..16 gate)
        writeCmd(c + 2, 3);   // STOP
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(parent, u32(c), nullptr, st) == 0, "4: skip -> STOP");
        check(g_cullCalls == 0, "4: no cull (got %d)", g_cullCalls);
        check(db2CommandCount() == 0, "4: no emit");
    }

    // ── Case 5: the direct setters (cmd 4..9) + RENDER (cmd 16) + STOP. ────
    // Identity parent: the 3x3 block must equal Ry*Rx*Rz exactly and the
    // translation column must be (1.5, -2.25, 0.5) exactly (T*R with an
    // identity parent keeps the T column verbatim).
    {
        CmdRecord* c = chainAt(0x4300);
        writeCmd(c, 4, 0, 1.5f);      // t.x
        writeCmd(c + 1, 5, 0, -2.25f);  // t.y
        writeCmd(c + 2, 6, 0, 0.5f);    // t.z
        writeCmd(c + 3, 7, 0, 0.1f);    // rotY
        writeCmd(c + 4, 8, 0, 0.2f);    // rotX
        writeCmd(c + 5, 9, 0, 0.3f);    // rotZ
        writeCmd(c + 6, 16, 2);         // RENDER, model idx 2
        writeCmd(c + 7, 3);             // STOP
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(ident, u32(c), nullptr, st) == 0, "5: STOP -> 0");
        check(g_cullCalls == 1, "5: 1 cull (got %d)", g_cullCalls);
        check(g_cullWin0 == 0x5A00u, "5: win0 via WgpGetWin0 (got 0x%x)",
              g_cullWin0);
        check(g_getWin0Group == GROUP, "5: WgpGetWin0 got the group (got 0x%x)",
              g_getWin0Group);
        check(g_cullDatHead == u32(cullHead(2)), "5: cull datHead = table[2].ptr "
              "(got 0x%x)", g_cullDatHead);
        // The reference matrix (the documented sequence, identity parent).
        ALMatrix exp;
        refBuildMatrix(exp, ident, ALVector{1.5f, -2.25f, 0.5f}, 0.1f, 0.2f, 0.3f);
        check(matEq(g_cullM, exp), "5: matrix matches the reference sequence");
        // Independent hard checks: 3x3 = Ry(0.1)*Rx(0.2)*Rz(0.3); the
        // translation column exact.
        ALMatrix r;
        sceVu0UnitMatrix(r);
        sceVu0RotMatrixZ(0.3f, r, r);
        sceVu0RotMatrixX(0.2f, r, r);
        sceVu0RotMatrixY(0.1f, r, r);
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col)
                check(g_cullM.m[row][col] == r.m[row][col],
                      "5: 3x3 block (%d,%d) %g != %g", row, col,
                      g_cullM.m[row][col], r.m[row][col]);
        const float expT[3] = {1.5f, -2.25f, 0.5f};
        for (int row = 0; row < 3; ++row)
            check(g_cullM.m[row][3] == expT[row], "5: translation col %d", row);
        // The emission: sisFlag=1 + texHead=null -> the no-texture Sis core:
        // sub-windows [2]/[4]/[8], DB2_SIS, passes 1/2/3, headers 0x90/0x10/0xa0.
        check(db2CommandCount() == 3, "5: 3 emits (got %zu)", db2CommandCount());
        if (db2CommandCount() == 3) {
            const auto& L = db2CommandList();
            const uint32_t expWin[4] = {0, winArray[2], winArray[4], winArray[8]};
            const uint32_t expHdr[4] = {0, 0x90, 0x10, 0xa0};
            for (int pass = 1; pass <= 3; ++pass) {
                const Db2Command& cm = L[pass - 1];
                check(cm.win == expWin[pass], "5: win (got 0x%x)", cm.win);
                check(cm.pass == static_cast<uint32_t>(pass), "5: pass");
                check(cm.variant == DB2_SIS, "5: variant DB2_SIS (got %u)",
                      cm.variant);
                check(cm.data == rawBase(pass) + expHdr[pass], "5: data ptr "
                      "(header 0x%x, got %p)", expHdr[pass],
                      (const void*)cm.data);
                check(matEq(cm.matrix, g_cullM), "5: emitted matrix == cull matrix");
            }
        }
    }

    // ── Case 6: the animation setters (cmd 10..12) + RENDER. ───────────────
    {
        static const float anim[4] = {10.0f, 20.0f, 30.0f, 40.0f};
        CmdRecord* c = chainAt(0x4400);
        writeCmd(c, 10, 2);      // t.x = anim[2]
        writeCmd(c + 1, 11, 1);  // t.y = anim[1]
        writeCmd(c + 2, 12, 3);  // t.z = anim[3]
        writeCmd(c + 3, 16, 2);
        writeCmd(c + 4, 3);
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(ident, u32(c), anim, st) == 0, "6: STOP -> 0");
        check(g_cullCalls == 1, "6: 1 cull");
        ALMatrix exp;
        refBuildMatrix(exp, ident, ALVector{30.0f, 20.0f, 40.0f}, 0, 0, 0);
        check(matEq(g_cullM, exp), "6: anim matrix");
        const float expT[3] = {30.0f, 20.0f, 40.0f};
        for (int row = 0; row < 3; ++row)
            check(g_cullM.m[row][3] == expT[row], "6: translation col %d", row);
        check(db2CommandCount() == 3, "6: 3 emits");
    }

    // ── Case 7: anim == null -> the animation setters are NO-OPS. ──────────
    {
        CmdRecord* c = chainAt(0x4500);
        writeCmd(c, 10, 2);
        writeCmd(c + 1, 11, 1);
        writeCmd(c + 2, 12, 3);
        writeCmd(c + 3, 16, 2);
        writeCmd(c + 4, 3);
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(ident, u32(c), nullptr, st) == 0, "7: STOP -> 0");
        check(g_cullCalls == 1, "7: 1 cull (RENDER still runs)");
        check(matEq(g_cullM, ident), "7: null anim -> identity matrix");
        check(db2CommandCount() == 3, "7: 3 emits");
    }

    // ── Case 8: the animation rotation (cmd 13) + the wrap loop. ───────────
    // anim[0] = -720 degrees: rotY = -720 * DEG2RAD, then wrap until >= NEGPI.
    {
        static const float anim[4] = {-720.0f, 0.0f, 0.0f, 0.0f};
        CmdRecord* c = chainAt(0x4600);
        writeCmd(c, 13, 0);      // rotY = anim[0] * DEG2RAD; wrap
        writeCmd(c + 1, 16, 2);
        writeCmd(c + 2, 3);
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(ident, u32(c), anim, st) == 0, "8: STOP -> 0");
        check(g_cullCalls == 1, "8: 1 cull");
        float ry = anim[0] * DEG2RAD;
        while (ry < NEGPI) ry += TWOPI;
        ALMatrix exp;
        refBuildMatrix(exp, ident, ALVector{}, ry, 0, 0);
        check(matEq(g_cullM, exp), "8: wrapped rotY matrix");
        check(ry >= NEGPI && ry < 0.0f, "8: wrap landed in [NEGPI, 0) "
              "(got %g)", ry);
    }

    // ── Case 9: the wrap runs even with anim == null (the cbz falls through
    //     into the wrap block; only the multiplication is gated). ───────────
    {
        CmdRecord* c = chainAt(0x4700);
        writeCmd(c, 9, 0, -4.0f);   // rotZ (direct, radians)
        writeCmd(c + 1, 15, 0);     // anim rotZ wrap (anim null -> wrap only)
        writeCmd(c + 2, 16, 2);
        writeCmd(c + 3, 3);
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(ident, u32(c), nullptr, st) == 0, "9: STOP -> 0");
        check(g_cullCalls == 1, "9: 1 cull");
        float rz = -4.0f;
        while (rz < NEGPI) rz += TWOPI;
        check(rz > 0.0f, "9: reference wrapped once (got %g)", rz);
        ALMatrix exp;
        refBuildMatrix(exp, ident, ALVector{}, 0, 0, rz);
        check(matEq(g_cullM, exp), "9: null-anim wrap matrix");
    }

    // ── Case 10: the cull gate (PdbCheckBound < 0 -> no emission). ─────────
    {
        CmdRecord* c = chainAt(0x4800);
        writeCmd(c, 16, 2);
        writeCmd(c + 1, 3);
        resetSeams();
        g_cullRet = -1;
        clearDb2Commands();
        check(TreeComRend(ident, u32(c), nullptr, st) == 0, "10: STOP -> 0");
        check(g_cullCalls == 1, "10: cull WAS called");
        check(db2CommandCount() == 0, "10: culled -> no emit");
    }

    // ── Case 11: the RENDER model-index sign extension (idx = -1 reads the
    //     table entry BEFORE the pairs array). Culled so pdbRendModel (which
    //     would dereference modelTable[-1]) is not reached. ─────────────────
    {
        CmdRecord* c = chainAt(0x4900);
        writeCmd(c, 16, static_cast<uint16_t>(-1));  // idx = 0xFFFF (int16 -1)
        writeCmd(c + 1, 3);
        resetSeams();
        g_cullRet = -1;
        clearDb2Commands();
        // The word the original would read at tag + (-1)*8 = the 8 bytes
        // BEFORE the pairs array (region + 0x1FF8) - a known sentinel.
        *reinterpret_cast<uint32_t*>(region + 0x1FF8) = 0xDEADBEEFu;
        check(TreeComRend(ident, u32(c), nullptr, st) == 0, "11: STOP -> 0");
        check(g_cullCalls == 1, "11: cull called");
        const uint32_t expHead = 0xDEADBEEFu;
        check(g_cullDatHead == expHead, "11: signed idx offset (got 0x%x, want "
              "0x%x)", g_cullDatHead, expHead);
        check(db2CommandCount() == 0, "11: culled -> no emit");
    }

    // ── Case 12: SUBTREE (cmd 1) - the recursion + continuation. ───────────
    // Outer: [t.x=3][SUBTREE][...inner...][t.z=-2.5][RENDER][STOP]
    //   m0 = parent * T(3,0,0) (the SUBTREE matrix at the recursion point);
    //   inner (fresh state, parent = m0): [t.y=1.5][RENDER][END]:
    //     render matrix = m0 * T(0,1.5,0); END returns the continuation;
    //   outer resumes at the continuation: t.z = -2.5 (outer state kept
    //   (3, 0, -2.5)); RENDER matrix = parent * T(3,0,-2.5).
    {
        CmdRecord* c = chainAt(0x4A00);
        writeCmd(c, 4, 0, 3.0f);      // outer t.x = 3
        writeCmd(c + 1, 1);           // SUBTREE -> recurse at c+2
        writeCmd(c + 2, 5, 0, 1.5f);  // inner t.y = 1.5
        writeCmd(c + 3, 16, 2);       // inner RENDER
        writeCmd(c + 4, 2);           // END -> continuation = (c+4)+8
        writeCmd(c + 5, 6, 0, -2.5f); // outer t.z = -2.5 (resumed state)
        writeCmd(c + 6, 16, 2);       // outer RENDER
        writeCmd(c + 7, 3);           // STOP
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(parent, u32(c), nullptr, st) == 0, "12: STOP -> 0");
        check(g_cullCalls == 2, "12: 2 culls (inner + outer, got %d)",
              g_cullCalls);
        check(db2CommandCount() == 6, "12: 6 emits (2 x 3 passes, got %zu)",
              db2CommandCount());
        if (db2CommandCount() == 6) {
            ALMatrix m0;
            refBuildMatrix(m0, parent, ALVector{3.0f, 0.0f, 0.0f}, 0, 0, 0);
            ALMatrix mIn;
            refBuildMatrix(mIn, m0, ALVector{0.0f, 1.5f, 0.0f}, 0, 0, 0);
            ALMatrix mOut;
            refBuildMatrix(mOut, parent, ALVector{3.0f, 0.0f, -2.5f}, 0, 0, 0);
            const auto& L = db2CommandList();
            for (int i = 0; i < 3; ++i) {
                check(matEq(L[i].matrix, mIn),
                      "12: inner RENDER matrix (pass %d)", i + 1);
                check(matEq(L[3 + i].matrix, mOut),
                      "12: outer RENDER matrix (pass %d)", i + 4);
            }
            // Inner emits first (recursion), sub-windows [2]/[4]/[8].
            check(L[0].win == winArray[2] && L[1].win == winArray[4] &&
                  L[2].win == winArray[8], "12: inner window order");
            check(L[3].win == winArray[2] && L[4].win == winArray[4] &&
                  L[5].win == winArray[8], "12: outer window order");
        }
    }

    // ── Case 13: a dead SUBTREE propagates the 0 (inner STOP -> outer 0). ──
    {
        CmdRecord* c = chainAt(0x4B00);
        writeCmd(c, 1);                 // SUBTREE
        writeCmd(c + 1, 4, 0, 1.0f);    // inner t.x (sets state, no render)
        writeCmd(c + 2, 3);             // inner STOP -> 0
        resetSeams();
        clearDb2Commands();
        check(TreeComRend(parent, u32(c), nullptr, st) == 0, "13: dead subtree "
              "-> 0");
        check(g_cullCalls == 0, "13: no cull");
        check(db2CommandCount() == 0, "13: no emit");
    }

    // ── Case 14: trRilSetRendWindow (0x205d94) - the fill order + args. ────
    {
        uint32_t table[7] = {0, 0, 0, 0, 0, 0, 0};
        for (int i = 0; i < 16; ++i) g_setSeam.wins[i] = 0x2000 + i * 100;
        std::memset(g_setSeam.groups, 0, sizeof(g_setSeam.groups));
        std::memset(g_setSeam.idxs, -1, sizeof(g_setSeam.idxs));
        g_setSeam.calls = 0;
        TreeWindowState wst;
        wst.hWinGroup = 0x77AAu;
        wst.rendWindowTable = table;
        wst.wgpGetWin0 = setSeamWgpGetWin0;
        wst.wgpGetWin = setSeamWgpGetWin;
        trRilSetRendWindow(wst);
        const uint32_t exp[7] = {g_setSeam.wins[0], g_setSeam.wins[1],
                                 g_setSeam.wins[3], g_setSeam.wins[2],
                                 g_setSeam.wins[4], g_setSeam.wins[8],
                                 g_setSeam.wins[8]};
        for (int i = 0; i < 7; ++i)
            check(table[i] == exp[i], "14: table[%d] = 0x%x (want 0x%x)", i,
                  table[i], exp[i]);
        check(g_setSeam.calls == 7, "14: 7 getter calls (got %d)",
              g_setSeam.calls);
        const int expIdx[7] = {0, 1, 3, 2, 4, 8, 8};
        for (int i = 0; i < 7; ++i) {
            check(g_setSeam.groups[i] == 0x77AAu, "14: call %d got the group",
                  i);
            check(g_setSeam.idxs[i] == expIdx[i], "14: call %d idx = %d "
                  "(want %d)", i, g_setSeam.idxs[i], expIdx[i]);
        }
        // The default helper seams: identity.
        check(treeSetDefaultWgpGetWin0(0x1234) == 0x1234, "14: default win0");
        check(treeSetDefaultWgpGetWin(0x1234, 5) == 0x1234, "14: default win");
    }

    // ── Case 15: the no-op stubs run with no observable side effect. ───────
    {
        resetSeams();
        clearDb2Commands();
        trRilRendOkiTree(0x11, 0x22);
        trRilRendOkiTreeEX(0x11, 0x22);
        trRilRendOkiChild(0x11, 0x22);
        check(g_cullCalls == 0, "15: stubs are no-ops (no cull)");
        check(db2CommandCount() == 0, "15: stubs are no-ops (no emit)");
    }

    // ── Case 16: buildTreeComRenderState - the PENDING defaults. ───────────
    {
        dgf::GameState gs{};
        TreeComRenderState built = buildTreeComRenderState(gs);
        check(built.mapAnimModDatTag == nullptr, "16: tag PENDING");
        check(built.mapAnimModDatHead == nullptr, "16: head PENDING");
        check(built.sectionTextureDatHead == nullptr, "16: tex PENDING");
        check(built.hWinGroup == 0, "16: group PENDING");
        check(built.winArray == nullptr, "16: winArray PENDING");
        check(built.wgpGetWin0 == treeDefaultWgpGetWin0, "16: win0 seam set");
        check(built.pdbCheckBound == treeDefaultPdbCheckBound,
              "16: cull seam set");
        // The default seams behave (identity / no cull).
        check(treeDefaultWgpGetWin0(0xBEEF) == 0xBEEF, "16: identity win0");
        check(treeDefaultPdbCheckBound(1, ALMatrix{}, nullptr) == 0,
              "16: no-cull default");
    }

    lowfx::lowFree(region, REGION);
    if (g_fails) {
        std::fprintf(stderr, "%d FAILURES\n", g_fails);
        return 1;
    }
    std::printf("tree_render_test: all checks passed\n");
    return 0;
}
