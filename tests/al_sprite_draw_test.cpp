// al_sprite_draw_test.cpp — byte-exact lock test for the ALSpriteDraw /
// ALSpriteDrawGLES port (src/graphics/al_sprite_draw.h).
//
// Defines the al:: seams as RECORDING fixtures. Each test builds a crafted
// ALSpriteDraw / ALSpriteDrawGLES, runs one ported method, and asserts the
// exact operation sequence (control flow + field accesses + return values) the
// port must preserve. The in-scope vtable slot mapping (the ALSpriteDraw vtable
// @0x45c0a0 + the ALSpriteDrawGLES vtable @0x484d38) is locked by checking the
// per-class slot tables against the ported functions.
//
// The two Draw methods' NEON float math is re-implemented in C++ (see the
// UNCERTAINTY notes in al_sprite_draw.h); this test locks their guards, field
// accesses, seam calls and return values, not the exact float pipeline.

#include "../src/graphics/al_sprite_draw.h"

#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

namespace al = dgf::gfx::al;

// ── The recording log ───────────────────────────────────────────────────────
static int g_failures = 0;
inline std::vector<std::string>& sd_log() { static std::vector<std::string> l; return l; }
inline void sd_rec(const char* s) { sd_log().push_back(s); }
inline void sd_recf(const char* f, long v) { sd_log().push_back(std::string(f) + "=" + std::to_string(v)); }
inline void sd_reset() { sd_log().clear(); }
inline void sd_expect(const std::vector<std::string>& want, const char* name) {
    if (sd_log() != want) {
        std::printf("FAIL %s:\n  got: ", name);
        for (auto& s : sd_log()) std::printf("[%s] ", s.c_str());
        std::printf("\n  want: ");
        for (auto& s : want) std::printf("[%s] ", s.c_str());
        std::printf("\n");
        g_failures++;
    } else {
        std::printf("ok   %s\n", name);
    }
}
inline void sd_check(bool c, const char* name) {
    if (!c) { std::printf("FAIL %s\n", name); g_failures++; }
    else std::printf("ok   %s\n", name);
}

// ── The bump allocator (the allocator seams return fresh memory) ────────────
struct AllocPool {
    unsigned char buf[16384];
    size_t off = 0;
    void* alloc(size_t n) { size_t a = off; off += (n + 7) & ~size_t(7); return buf + a; }
    void reset() { off = 0; }
};
static AllocPool g_pool;

// ── The seam fixtures (recording) — dgf::gfx::al ────────────────────────────
namespace dgf { namespace gfx { namespace al {

// a tiny fake vlist whose vtable[1] records the destroy call
static void fx_vlistDestroy(ALVertexList* v) { sd_rec("VlistDestroy"); (void)v; }
static const void* fx_vlist_vtable[2] = { nullptr, (const void*)&fx_vlistDestroy };
static ALVertexConnect g_vlist_connect;

static void* fx_alloc2(uint32_t size) { sd_recf("Alloc2", size); return g_pool.alloc(size); }
static void* fx_allocTagged(uint32_t size, uint32_t tag, uint32_t a3) {
    (void)tag; (void)a3; sd_recf("AllocTagged", size); return g_pool.alloc(size);
}
static void* fx_allocTaggedB(uint32_t size, uint32_t tag, uint32_t a3) {
    (void)tag; (void)a3; sd_recf("AllocTaggedB", size); return g_pool.alloc(size);
}
static void fx_freePtr(void* p) { (void)p; sd_rec("Free"); }

static ALVertexList* fx_vlistCreate(int32_t kind, int32_t a2, int32_t a3) {
    (void)a2; (void)a3; sd_recf("VlistCreate", kind);
    static ALVertexList v = { (const void*)&fx_vlist_vtable, &g_vlist_connect };
    return &v;
}
static ALVertexList* fx_vlistBuild(void* buf, void* global) { (void)buf; (void)global; return nullptr; }

// the ALDraw base init (0x3bc250)
static void fx_baseInit(void* this_) { (void)this_; sd_rec("BaseInit"); }
// the connect chain: A (ALVertexList) -> L (ALVertexConnect) -> C (ALVertexList)
static al::ALVertexList    g_A;   // src->vlist
static al::ALVertexConnect g_L;   // the connect object (A->list)
static al::ALVertexList    g_C;   // the current vlist (L->current = this->vlist)
static al::ALVertexList* g_lazyInitTarget = nullptr;
static void fx_lazyInit0(void* L) { sd_rec("LazyInit0"); ((al::ALVertexConnect*)L)->current = g_lazyInitTarget; }
static void fx_connect23(void* L) { (void)L; sd_rec("Connect23"); }
static const void* g_connect_vt[24];  // [0]=lazy init, [23]=connect method

static float g_bounds[8] = {1,2,3,4,5,6,7,8};
static void* fx_getBounds(void* texNoObj, void* texNo) { (void)texNoObj; (void)texNo; sd_rec("GetBounds"); return &g_bounds; }

static const void* g_matrix = (const void*)0xdead;
static void fx_transform4(void* out, const void* matrix, const float* point) {
    (void)out; (void)point; if (matrix == g_matrix) sd_rec("Transform4");
}

// bind all the seams
static void sd_bindSeams() {
    s_alloc2       = fx_alloc2;
    s_allocTagged  = fx_allocTagged;
    s_allocTaggedB = fx_allocTaggedB;
    s_freePtr      = fx_freePtr;
    s_vlistCreate  = fx_vlistCreate;
    s_vlistBuild   = fx_vlistBuild;
    s_getBounds    = fx_getBounds;
    s_transform4   = fx_transform4;
    s_drawBaseInit = fx_baseInit;
    g_connect_vt[0]  = (const void*)&fx_lazyInit0;
    g_connect_vt[23] = (const void*)&fx_connect23;
}

}}}  // namespace dgf::gfx::al

// ── Test 1: the in-scope vtable slot mapping ────────────────────────────────
static void test_vtableSlots() {
    const al::VtableSlots& b = al::ALSpriteDraw_Slots();
    sd_check(b.slot1  == reinterpret_cast<void*>(&al::ALSpriteDraw_Dtor), "base.slot1==Dtor(0x2c26c8)");
    sd_check(b.slot15 == reinterpret_cast<void*>(&al::ALSpriteDraw_Draw), "base.slot15==Draw(0x2c296c)");
    sd_check(b.slot21 == reinterpret_cast<void*>(&al::ALSpriteDraw_Clone), "base.slot21==Clone(0x2c38c4)");
    sd_check(b.slot29 == nullptr, "base.slot29==null");

    const al::VtableSlots& g = al::ALSpriteDrawGLES_Slots();
    sd_check(g.slot1  == reinterpret_cast<void*>(&al::ALSpriteDrawGLES_Dtor), "gles.slot1==Dtor(0x388fe0)");
    sd_check(g.slot15 == reinterpret_cast<void*>(&al::ALSpriteDrawGLES_Draw), "gles.slot15==Draw(0x389010)");
    sd_check(g.slot21 == reinterpret_cast<void*>(&al::ALSpriteDrawGLES_Clone), "gles.slot21==Clone(0x3895e4)");
    sd_check(g.slot29 == reinterpret_cast<void*>(&al::ALSpriteDrawGLES_IsCell), "gles.slot29==IsCell(0x3895e0)");
}

// ── Test 2: ALSpriteDraw default ctor @0x2c315c ─────────────────────────────
static void test_baseDefaultCtor() {
    sd_reset(); g_pool.reset();
    al::ALSpriteDraw s; std::memset(&s, 0xAB, sizeof(s));
    al::ALSpriteDraw_DefaultCtor(&s);
    sd_expect({"VlistCreate=6"}, "baseDefaultCtor.seq");
    sd_check(s.holder2c == nullptr, "baseDefaultCtor.holder2c==0");
    sd_check(s.baseLastTex == nullptr, "baseDefaultCtor.baseLastTex==0");
    sd_check(s.field3e == 0, "baseDefaultCtor.field3e==0");
    sd_check(s.vlist != nullptr, "baseDefaultCtor.vlist set");
}

// ── Test 3: ALSpriteDraw connect/complete-object ctor @0x2c3100 ─────────────
static void test_baseConnectCtor() {
    sd_reset(); g_pool.reset();
    // the connect chain: A -> L -> C (current non-null, no lazy init)
    al::g_A.list = &al::g_L;
    al::g_L.vtable = (const void*)&al::g_connect_vt;
    al::g_L.current = &al::g_C;
    al::g_C.vtable = (const void*)&al::fx_vlist_vtable;

    al::ALSpriteDraw src; std::memset(&src, 0, sizeof(src));
    src.holder2c = (al::ALVertexList*)0xB2;
    src.field3e = 0x99;
    src.vlist = &al::g_A;

    al::ALSpriteDraw dst; std::memset(&dst, 0xFF, sizeof(dst));
    al::ALSpriteDraw_ConnectCtor(&dst, &src, nullptr);

    sd_expect({"BaseInit", "Connect23"}, "connectCtor.seq");
    sd_check(dst.holder2c == (void*)0xB2, "connectCtor.holder2c=src");
    sd_check(dst.baseLastTex == nullptr, "connectCtor.baseLastTex=0");
    sd_check(dst.field3e == 0x99, "connectCtor.field3e=src");
    sd_check(dst.vlist == &al::g_C, "connectCtor.vlist=src->vlist->list->current");
    sd_check(dst.field04 == 0xFFFFFFFFu, "connectCtor.ALDraw fields not copied");

    // the lazy-init path (current == null): L->vtable[0] is called, current set
    sd_reset();
    al::g_L.current = nullptr;
    al::g_lazyInitTarget = &al::g_C;
    al::ALSpriteDraw dst2; std::memset(&dst2, 0, sizeof(dst2));
    al::ALSpriteDraw_ConnectCtor(&dst2, &src, nullptr);
    sd_expect({"BaseInit", "Connect23", "LazyInit0"}, "connectCtor.lazy.seq");
    sd_check(dst2.vlist == &al::g_C, "connectCtor.lazy.vlist set after lazy init");
}

// ── Test 4: ALSpriteDraw::Clone @0x2c38c4 ───────────────────────────────────
static void test_baseClone() {
    sd_reset(); g_pool.reset();
    al::g_A.list = &al::g_L;
    al::g_L.vtable = (const void*)&al::g_connect_vt;
    al::g_L.current = &al::g_C;
    al::ALSpriteDraw src; std::memset(&src, 0, sizeof(src));
    src.holder2c = (al::ALVertexList*)0xB2;
    src.vlist = &al::g_A;
    al::ALSpriteDraw* dst = al::ALSpriteDraw_Clone(&src, (void*)0xA3);
    sd_expect({"AllocTagged=64", "BaseInit", "Connect23"}, "baseClone.seq");  // 0x40 = 64
    sd_check(dst != nullptr, "baseClone.allocated");
    sd_check(dst->vlist == &al::g_C, "baseClone.vlist=connect chain current");
    sd_check(dst->holder2c == (void*)0xB2, "baseClone.holder2c=src");
    sd_check(dst->baseLastTex == nullptr, "baseClone.baseLastTex=0");
}

// ── Test 5: ~ALSpriteDraw @0x2c26c8 (frees the vlist via vtable[1]) ─────────
static void test_baseDtor() {
    sd_reset(); g_pool.reset();
    al::ALVertexList vl; vl.vtable = (const void*)&al::fx_vlist_vtable; vl.list = nullptr;
    al::ALSpriteDraw s; std::memset(&s, 0, sizeof(s));
    s.vlist = &vl;
    al::ALSpriteDraw_Dtor(&s);
    sd_expect({"VlistDestroy"}, "baseDtor.seq");
    sd_check(s.vlist == nullptr, "baseDtor.vlist=0");

    // the null-vlist path (no destroy call)
    sd_reset();
    al::ALSpriteDraw s2; std::memset(&s2, 0, sizeof(s2));
    al::ALSpriteDraw_Dtor(&s2);
    sd_expect({}, "baseDtor.null.noop");
}

// ── Test 6: ALSpriteDraw::Draw @0x2c296c (the texNo==-1 guard + state update) ─
static void test_baseDraw() {
    sd_reset(); g_pool.reset();
    al::ALMaterial mat; mat.texture = (al::ALTextureImp*)0xD1;
    al::ALSpriteDraw s; std::memset(&s, 0, sizeof(s));
    s.field12 = -1; s.matObj = &mat;
    sd_check(al::ALSpriteDraw_Draw(&s, 0, (const void*)0xdead) == 0, "baseDraw.texNo==-1 returns 0");
    sd_expect({}, "baseDraw.texNo==-1 no side effects");

    sd_reset();
    s.field12 = 5; s.baseLastTex = (void*)0; s.baseLastTexNo = 0;
    sd_check(al::ALSpriteDraw_Draw(&s, 0, (const void*)0xdead) == 0, "baseDraw.texNo=5 returns 0");
    sd_expect({"GetBounds"}, "baseDraw.getBounds called");
    sd_check(s.baseLastTex == (void*)0xD1, "baseDraw.baseLastTex=texture");
    sd_check(s.baseLastTexNo == 5, "baseDraw.baseLastTexNo=5");
}

// ── Test 7: ALSpriteDrawGLES default ctor @0x3893c8 ─────────────────────────
static void test_glesDefaultCtor() {
    sd_reset(); g_pool.reset();
    al::ALSpriteDrawGLES s; std::memset(&s, 0xAB, sizeof(s));
    al::ALSpriteDrawGLES_DefaultCtor(&s);
    sd_expect({"VlistCreate=6"}, "glesDefaultCtor.seq");
    sd_check(s.glesLastFrame == 0, "glesDefaultCtor.glesLastFrame=0");
    sd_check(s.glesLastTex == nullptr, "glesDefaultCtor.glesLastTex=0");
    float wantC = al::bits_to_float(0x46fffe00u);
    sd_check(std::memcmp(&s.glesCenterX, &wantC, 4) == 0, "glesDefaultCtor.glesCenterX=0x46fffe00");
    sd_check(std::memcmp(&s.glesCenterY, &wantC, 4) == 0, "glesDefaultCtor.glesCenterY=0x46fffe00");
    sd_check(s.vlist != nullptr, "glesDefaultCtor.vlist set (base)");
}

// ── Test 8: ALSpriteDrawGLES::Clone @0x3895e4 ───────────────────────────────
static void test_glesClone() {
    sd_reset(); g_pool.reset();
    al::g_A.list = &al::g_L;
    al::g_L.vtable = (const void*)&al::g_connect_vt;
    al::g_L.current = &al::g_C;
    al::ALSpriteDraw src; std::memset(&src, 0, sizeof(src));
    src.holder2c = (al::ALVertexList*)0xB2;
    src.vlist = &al::g_A;
    al::ALSpriteDrawGLES* dst = al::ALSpriteDrawGLES_Clone(&src, (void*)0xA3);
    sd_expect({"Alloc2=84", "BaseInit", "Connect23"}, "glesClone.seq");  // 0x54 = 84
    sd_check(dst != nullptr, "glesClone.allocated");
    sd_check(dst->vlist == &al::g_C, "glesClone.vlist=connect chain current");
    sd_check(dst->holder2c == (void*)0xB2, "glesClone.holder2c=src");
    sd_check(dst->glesLastTex == nullptr, "glesClone.glesLastTex=0");
    float want = al::bits_to_float(0x46fffe00u);
    sd_check(std::memcmp(&dst->glesCenterX, &want, 4) == 0, "glesClone.glesCenterX=0x46fffe00");
    sd_check(std::memcmp(&dst->glesCenterY, &want, 4) == 0, "glesClone.glesCenterY=0x46fffe00");
}

// ── Test 8b: ALSpriteDrawGLES complete-object/connect ctor @0x3893ec ────────
static void test_glesConnectCtor() {
    sd_reset(); g_pool.reset();
    al::g_A.list = &al::g_L;
    al::g_L.vtable = (const void*)&al::g_connect_vt;
    al::g_L.current = &al::g_C;
    al::ALSpriteDraw src; std::memset(&src, 0, sizeof(src));
    src.holder2c = (al::ALVertexList*)0xB2;
    src.vlist = &al::g_A;
    al::ALSpriteDrawGLES s; std::memset(&s, 0, sizeof(s));
    al::ALSpriteDrawGLES_ConnectCtor(&s, &src, nullptr);
    sd_expect({"BaseInit", "Connect23"}, "glesConnectCtor.seq");
    sd_check(s.vlist == &al::g_C, "glesConnectCtor.vlist=connect chain current");
    sd_check(s.holder2c == (void*)0xB2, "glesConnectCtor.holder2c=src");
    sd_check(s.glesLastTex == nullptr, "glesConnectCtor.glesLastTex=0");
    float want = al::bits_to_float(0x46fffe00u);
    sd_check(std::memcmp(&s.glesCenterX, &want, 4) == 0, "glesConnectCtor.glesCenterX=0x46fffe00");
    sd_check(std::memcmp(&s.glesCenterY, &want, 4) == 0, "glesConnectCtor.glesCenterY=0x46fffe00");
}

// ── Test 9: ~ALSpriteDrawGLES @0x388fe0 (delegates to the base dtor) ────────
static void test_glesDtor() {
    sd_reset(); g_pool.reset();
    al::ALVertexList vl; vl.vtable = (const void*)&al::fx_vlist_vtable; vl.list = nullptr;
    al::ALSpriteDrawGLES s; std::memset(&s, 0, sizeof(s));
    s.vlist = &vl;
    al::ALSpriteDrawGLES_Dtor(&s);
    sd_expect({"VlistDestroy"}, "glesDtor.seq");
    sd_check(s.vlist == nullptr, "glesDtor.vlist=0");
}

// ── Test 10: ALSpriteDrawGLES::IsCell @0x3895e0 (stub, always 0) ────────────
static void test_isCell() {
    al::ALSpriteDrawGLES s; std::memset(&s, 0, sizeof(s));
    sd_check(al::ALSpriteDrawGLES_IsCell(&s) == 0, "IsCell returns 0");
}

// ── Test 11: the vertex-list globals (SetupVertexList / CreateGet / Extend) ─
// a fake manager whose vtable[106] records the tail call
static void fx_mgrVt106(void* mgr, uint32_t field14) { (void)mgr; sd_recf("MgrVt106", field14); }
static const void* g_mgr_vt[107];

static void sd_bindVertexGlobals(void** mgr, void** buf1, void** buf2, int32_t* cap, int32_t* cnt, int32_t* cnt2) {
    al::s_glMgr = mgr; al::s_glBuf1 = buf1; al::s_glBuf2 = buf2;
    al::s_glCap = cap; al::s_glCnt = cnt; al::s_glCnt2 = cnt2;
}

static void test_vertexGlobals() {
    sd_reset(); g_pool.reset();
    // a fake manager object (its vtable at [0], vtable[106] = fx_mgrVt106)
    unsigned char mgrMem[64]; std::memset(mgrMem, 0, sizeof(mgrMem));
    g_mgr_vt[0] = (const void*)&g_mgr_vt;  // self-ref so [mgr][0] = &g_mgr_vt
    g_mgr_vt[106] = (const void*)&fx_mgrVt106;
    void* mgr = mgrMem;
    *reinterpret_cast<void**>(mgr) = (void*)&g_mgr_vt;

    void* buf1 = g_pool.alloc(16); void* buf2 = g_pool.alloc(16);
    int32_t cap = 0x30, cnt = 0x30, cnt2 = 0x30;

    // SetupVertexList: mgr present -> tail-call vtable[106] with field14=cap
    sd_reset();
    sd_bindVertexGlobals(&mgr, &buf1, &buf2, &cap, &cnt, &cnt2);
    al::ALSpriteDrawGLES_SetupVertexList((void*)0x999);
    sd_expect({"MgrVt106=48"}, "SetupVertexList.mgr.tail106");  // cap=0x30=48

    // SetupVertexList: mgr null -> no-op
    sd_reset();
    void* nullMgr = nullptr;
    sd_bindVertexGlobals(&nullMgr, &buf1, &buf2, &cap, &cnt, &cnt2);
    al::ALSpriteDrawGLES_SetupVertexList((void*)0x999);
    sd_expect({}, "SetupVertexList.null.noop");

    // CreateGetConnectVertexList: mgr already present -> return mgr
    sd_reset();
    sd_bindVertexGlobals(&mgr, &buf1, &buf2, &cap, &cnt, &cnt2);
    void* r = al::ALSpriteDrawGLES_CreateGetConnectVertexList((void*)0x999);
    sd_check(r == mgr, "CreateGet.mgr present returns mgr");
    sd_expect({}, "CreateGet.mgr present no alloc");

    // CreateGetConnectVertexList: mgr null -> alloc mgr + buf1, set globals, SetupVertexList
    sd_reset(); g_pool.reset();
    *reinterpret_cast<void**>(g_pool.buf) = (void*)&g_mgr_vt;  // the AL framework sets the manager's vtable at construction
    void* nullMgr2 = nullptr;
    sd_bindVertexGlobals(&nullMgr2, &buf1, &buf2, &cap, &cnt, &cnt2);
    r = al::ALSpriteDrawGLES_CreateGetConnectVertexList((void*)0x999);
    sd_expect({"AllocTagged=1152", "AllocTaggedB=96", "MgrVt106=48"}, "CreateGet.mgr null alloc+setup");
    // 0x480=1152 (mgr), 0x60=96 (buf1); after setup, cap re-set to 0x30=48
    sd_check(r != nullptr, "CreateGet.allocated mgr");
    sd_check(*reinterpret_cast<int32_t*>(&cap) == 0x30, "CreateGet.cap=0x30");

    // ExtendVertexList: no grow (current+inc <= cap) -> return mgr, no alloc
    sd_reset();
    sd_bindVertexGlobals(&mgr, &buf1, &buf2, &cap, &cnt, &cnt2);
    cap = 0x30; cnt = 0x10; cnt2 = 0x10;
    void* e = al::ALSpriteDrawGLES_ExtendVertexList(mgr, 0x10);  // 0x10+0x10=0x20 <= 0x30
    sd_check(e == mgr, "Extend.noGrow returns mgr");
    sd_expect({}, "Extend.noGrow no alloc");
}

int main() {
    al::sd_bindSeams();
    test_vtableSlots();
    test_baseDefaultCtor();
    test_baseConnectCtor();
    test_baseClone();
    test_baseDtor();
    test_baseDraw();
    test_glesDefaultCtor();
    test_glesConnectCtor();
    test_glesClone();
    test_glesDtor();
    test_isCell();
    test_vertexGlobals();
    if (g_failures == 0) std::printf("\nALL TESTS PASSED\n");
    else std::printf("\n%d FAILURE(S)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
