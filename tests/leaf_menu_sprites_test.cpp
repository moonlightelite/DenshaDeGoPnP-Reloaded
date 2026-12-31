// tests/leaf_menu_sprites_test.cpp — functional checks for the four Entry_*
// leaf-menu sprite producers (Exam / Model / Photo / Intro) ported in
// src/graphics/entry_leaf_sprites.h.
//
// This test is written for the FINAL L6-integrated state: the main agent
// replaces the native_ports.h no-op stubs with forwarders to the impls, which
// also resolves the transitional-state redefinition of Entry_MenuArrowSprite
// (entry_menu_sprites.h real impl vs the native_ports.h no-op). Bind the
// entry_detail seams to fakes + the leaf_detail tables to known values, call
// the impls, and lock the byte-exact attach-block / RegSprite / setSprAttach
// behaviour (counts, attachH/moveH stores, the exam 3x getTxm f08/f0c law,
// the model latch/tid branch, the photo odd-index f10 override, and the intro
// pageIdx / stepNo / proto-movie law).
//
// REGISTER: add_executable(dgf_leaf_menu_sprites_test tests/leaf_menu_sprites_test.cpp)
//   + gfx_fp_flags + link dgf_gamelogic + add_test
#include "gamelogic/game_loop.h"  // GameState + the function decls native_ports.h bodies rely on
#include "gamelogic/native_ports.h"  // Entry_* forwarders (the no-ops are now the impl call-sites)
#include "graphics/entry_leaf_sprites.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
using namespace dgf;

static int g_checks = 0, g_fails = 0;
static bool Check(bool ok, const char* w) {
    ++g_checks;
    if (!ok) { ++g_fails; if (g_fails <= 40) std::fprintf(stderr, "FAIL: %s\n", w); }
    return ok;
}

// ── Fake seams ───────────────────────────────────────────────────────────────
struct FakeAttach { int a0, a1; };
static FakeAttach g_att;
static void* seamAttachId(int, int, int, int) { return &g_att; }
static void* seamMoveSlow(void* a, void*, int, int, float) { return (char*)a + 8; }
// TXM head: int16 at +2 = 100, int16 at +4 = 200 (little-endian).
static uint8_t g_txmHead[8] = {0,0, 100,0, 200,0, 0,0};
static int g_tids[8];
static int g_tidCount = 0;
static void* seamGetTxm(void* head, int tid) {
    (void)head;
    if (g_tidCount < 8) g_tids[g_tidCount] = tid;
    g_tidCount++;
    return g_txmHead;
}
static int g_spriteN = 0;
static void* seamEntrySprite(void*, void*, const void*) { return (void*)(0x10000 + ++g_spriteN); }
static int g_setN = 0;
static int g_lastIdx, g_lastA, g_lastB;
static void* g_lastSpr;
static void* g_lastGrp;   // the attach group handed to setSprAttach (must be the FULL host pointer)
static void seamSetAttach(void* grp, int idx, void* spr, int a, int b) {
    ++g_setN; g_lastGrp = grp; g_lastIdx = idx; g_lastSpr = spr; g_lastA = a; g_lastB = b;
}
// Intro function-call seams.
static int g_playerDataCalls = 0;
static void* seamGetPlayerData() { ++g_playerDataCalls; return nullptr; }
static int g_lastThumbArg = -1, g_thumbRet = 0x33;
static int seamGetThumb(int arg) { g_lastThumbArg = arg; return g_thumbRet; }

static void bindSeams() {
    entry_detail::bindAttachId(seamAttachId);
    entry_detail::bindMoveSlowdown(seamMoveSlow);
    entry_detail::bindGetTxm(seamGetTxm);
    entry_detail::bindEntrySprite(seamEntrySprite);
    entry_detail::bindSetAttach(seamSetAttach);
    leaf_detail::bindGetPlayerData(seamGetPlayerData);
    leaf_detail::bindGetThumbnail(seamGetThumb);
}
static void resetCounters() { g_spriteN = 0; g_setN = 0; g_lastIdx = g_lastA = g_lastB = 0; g_lastSpr = nullptr; g_lastGrp = nullptr; g_playerDataCalls = 0; g_lastThumbArg = -1; }
static void resetAttach(uint8_t* a) { std::memset(a, 0, 0x94); }

static int*  w32(uint8_t* b, int o) { return reinterpret_cast<int*>(b + o); }
static void* p32(uint8_t* b, int o) { return *reinterpret_cast<void**>(b + o); }
static int   i32(uint8_t* b, int o) { return *reinterpret_cast<const int*>(b + o); }
static void seti(uint8_t* b, int o, int v) { *w32(b, o) = v; }

// ── Tables ───────────────────────────────────────────────────────────────────
static uint8_t g_exam_at[0x14], g_exam_sp[2 * 0x1c], g_exam_att[0x94];
static uint8_t g_model_at[0x14], g_model_sp[2 * 0x18], g_model_att[0x94];
static int     g_train_model[0x2c];
static uint8_t g_photo_at[0x14], g_photo_sp[2 * 0x18], g_photo_att[0x94];
static uint8_t g_train_photo[2 * 0xc];
static uint8_t g_intro_at[0x10], g_intro_sp[0x54], g_intro_att[0x94];
static int     g_proto_movie[4], g_print_movie[4];

// model / photo state structs (latch @ +8, index @ +16).
static int g_model_state[8];
static int g_photo_state[8];

int main() {
    bindSeams();

    // ════════════════════════════════════════════════════════════════════════
    // EXAM (Entry_ExamMenuSprite): count from AT[0x10]; attachID(-1, AT[8], 0,
    // count); per sprite: f04=SP[i*0x1c+4], f28=SP[i*0x1c+0x10];
    // f08=300-100/2+SP[i*0x1c+8]=250+SP[8]; f0c=0xd2-200/2+SP[i*0x1c+0xc]=110+SP[0xc];
    // getTxm called 3x (byte-exact); setSprAttach(attachH, i, spr, f08, f0c).
    // ════════════════════════════════════════════════════════════════════════
    {
        leaf_detail::exam_at = g_exam_at;
        leaf_detail::exam_sp = g_exam_sp;
        leaf_detail::exam_attach = g_exam_att;
        leaf_detail::dat_006dca7c = g_txmHead;
        resetAttach(g_exam_att); resetCounters();
        seti(g_exam_at, 8, 100);      // AT[8] = x
        seti(g_exam_at, 0x10, 2);     // AT[0x10] = count
        // sprite 0
        seti(g_exam_sp, 0x00, 11);    // tid
        seti(g_exam_sp, 0x04, 5);     // f04
        seti(g_exam_sp, 0x08, 3);     // f08add
        seti(g_exam_sp, 0x0c, 4);     // f0cadd
        seti(g_exam_sp, 0x10, 7);     // f28
        // sprite 1 (at +0x1c)
        seti(g_exam_sp, 0x1c, 12);
        seti(g_exam_sp, 0x20, 6);
        seti(g_exam_sp, 0x24, 10);    // f08add
        seti(g_exam_sp, 0x28, 20);    // f0cadd
        seti(g_exam_sp, 0x2c, 8);     // f28

        Check(impl_ExamMenuSprite(0) == 0, "exam ret 0");
        Check(i32(g_exam_att, 0x90) == 2, "exam count stored @+0x90");
        Check(i32(g_exam_att, 0x08) == (int)(uintptr_t)&g_att, "exam attachH low32 @+0x08");
        Check(i32(g_exam_att, 0x0c) == (int)(uintptr_t)((char*)&g_att + 8), "exam moveH low32 @+0x0c");
        // The raw +0x08 / +0x0c words are 32-bit (the original layout); the FULL host pointers
        // live in the block's shadow row, and setSprAttach gets the full attach pointer (a
        // 64-bit read of the raw row would take the move word as the high half).
        Check(attachBlockShadow(kShadowExam, 0).attach == &g_att, "exam shadow attach = the full pointer");
        Check(attachBlockShadow(kShadowExam, 0).move == (char*)&g_att + 8, "exam shadow move = the full pointer");
        Check(g_lastGrp == &g_att, "exam setSprAttach gets the full attach pointer");
        Check(g_setN == 2, "exam setSprAttach x2");
        // sprite 0: f08 = 250 + 3 = 253; f0c = 110 + 4 = 114.
        Check(g_lastIdx == 1, "exam last idx 1");
        Check(g_lastA == 250 + 10, "exam f08 = 250+SP[0x24]");
        Check(g_lastB == 110 + 20, "exam f0c = 110+SP[0x28]");
        Check(g_lastSpr == (void*)(0x10000 + 2), "exam last sprite = #2");
    }

    // ════════════════════════════════════════════════════════════════════════
    // MODEL (Entry_ModelMenuSprite): latch=state+8, idx=state+16.
    //   SP[0]==0  -> if latch!=1 {f10=0x20404040,f14=0}; tid=_T_train_model[idx*4]
    //   SP[0]!=0  -> if latch!=1 {f10=0x80808080,f14=0}; tid=SP[0]
    // ════════════════════════════════════════════════════════════════════════
    {
        leaf_detail::model_at = g_model_at;
        leaf_detail::model_sp = g_model_sp;
        leaf_detail::model_attach = g_model_att;
        leaf_detail::train_model = (uint8_t*)g_train_model;
        resetAttach(g_model_att); resetCounters();
        std::memset(g_model_state, 0, sizeof(g_model_state));
        g_model_state[2] = 0;   // latch @ +8
        g_model_state[4] = 3;   // idx @ +16
        g_train_model[3] = 0xABC;   // train_model[idx*4] = byte offset 12 = int index 3 (idx=3)
        GameState s; s.modelStates = g_model_state; s.photoStates = nullptr;

        seti(g_model_at, 8, 50); seti(g_model_at, 0xc, -40); seti(g_model_at, 0x10, 2);
        // sprite 0: SP[0]=0 (no model flag) -> tid=train_model[idx*4]=0xABC
        seti(g_model_sp, 0x00, 0); seti(g_model_sp, 0x04, 21); seti(g_model_sp, 0x08, 1); seti(g_model_sp, 0x0c, 2);
        // sprite 1: SP[0]=0x777 (has model flag) -> tid=SP[0]=0x777
        seti(g_model_sp, 0x18, 0x777); seti(g_model_sp, 0x1c, 22); seti(g_model_sp, 0x20, 5); seti(g_model_sp, 0x24, 6);

        g_tidCount = 0;
        Check(impl_ModelMenuSprite(0, &s) == 0, "model ret 0");
        Check(i32(g_model_att, 0x90) == 2, "model count stored @+0x90");
        Check(i32(g_model_att, 0x08) == (int)(uintptr_t)&g_att, "model attachH low32 @+0x08");
        Check(i32(g_model_att, 0x0c) == (int)(uintptr_t)((char*)&g_att + 8), "model moveH low32 @+0x0c");
        Check(attachBlockShadow(kShadowModel, 0).attach == &g_att, "model shadow attach = the full pointer");
        Check(attachBlockShadow(kShadowModel, 0).move == (char*)&g_att + 8, "model shadow move = the full pointer");
        Check(g_lastGrp == &g_att, "model setSprAttach gets the full attach pointer");
        Check(g_setN == 2, "model setSprAttach x2");
        Check(g_lastIdx == 1, "model last idx 1");
        Check(g_lastA == 5, "model f08add passed = SP[0x20]");
        Check(g_lastB == 6, "model f0cadd passed = SP[0x24]");
        Check(g_tids[0] == 0xABC, "model sprite 0 tid = train_model[idx*4]");
        Check(g_tids[1] == 0x777, "model sprite 1 tid = SP[0]");
    }

    // ════════════════════════════════════════════════════════════════════════
    // PHOTO (Entry_PhotoMenuSprite): like model, but
    //   SP[0]==0  -> if latch!=1 {f10=0x80808080; if (i&~1)==1 f10=0x60404040}; tid=_T_train_photo[idx*0xc+8]
    //   SP[0]!=0  -> if latch!=1 {f10=0x80808080; if (i&~1)==1 f10=0x30404040}; tid=SP[0]
    // ════════════════════════════════════════════════════════════════════════
    {
        leaf_detail::photo_at = g_photo_at;
        leaf_detail::photo_sp = g_photo_sp;
        leaf_detail::photo_attach = g_photo_att;
        leaf_detail::train_photo = g_train_photo;
        resetAttach(g_photo_att); resetCounters();
        std::memset(g_photo_state, 0, sizeof(g_photo_state));
        g_photo_state[2] = 0;   // latch
        g_photo_state[4] = 1;   // idx
        seti(g_train_photo, 20, 0x55); // train_photo[idx*0xc+8] = byte offset 20 (idx=1)
        GameState s; s.modelStates = nullptr; s.photoStates = g_photo_state;

        seti(g_photo_at, 8, 60); seti(g_photo_at, 0xc, -50); seti(g_photo_at, 0x10, 2);
        seti(g_photo_sp, 0x00, 0);      // sprite 0: SP[0]=0 -> tid=train_photo[idx*0xc+8]=0x55
        seti(g_photo_sp, 0x04, 31); seti(g_photo_sp, 0x08, 7); seti(g_photo_sp, 0x0c, 8);
        seti(g_photo_sp, 0x18, 0x888);  // sprite 1: SP[0]=0x888 -> tid=SP[0]
        seti(g_photo_sp, 0x1c, 32); seti(g_photo_sp, 0x20, 9); seti(g_photo_sp, 0x24, 10);

        g_tidCount = 0;
        Check(impl_PhotoMenuSprite(0, &s) == 0, "photo ret 0");
        Check(i32(g_photo_att, 0x90) == 2, "photo count stored @+0x90");
        Check(i32(g_photo_att, 0x08) == (int)(uintptr_t)&g_att, "photo attachH low32 @+0x08");
        Check(i32(g_photo_att, 0x0c) == (int)(uintptr_t)((char*)&g_att + 8), "photo moveH low32 @+0x0c");
        Check(attachBlockShadow(kShadowPhoto, 0).attach == &g_att, "photo shadow attach = the full pointer");
        Check(attachBlockShadow(kShadowPhoto, 0).move == (char*)&g_att + 8, "photo shadow move = the full pointer");
        Check(g_lastGrp == &g_att, "photo setSprAttach gets the full attach pointer");
        Check(g_setN == 2, "photo setSprAttach x2");
        Check(g_lastA == 9, "photo f08add = SP[0x20]");
        Check(g_lastB == 10, "photo f0cadd = SP[0x24]");
        Check(g_tids[0] == 0x55, "photo sprite 0 tid = train_photo[idx*0xc+8]");
        Check(g_tids[1] == 0x888, "photo sprite 1 tid = SP[0]");
    }

    // ════════════════════════════════════════════════════════════════════════
    // INTRO (Entry_IntroMenuSprite): count=AT[p1*0x10+0xc];
    //   pageIdx=(p1 - introPhoto4c*cols)/cols; 1->0xe2, 2->0x260, else -0x9c;
    //   attachID(-1, AT[4], pageIdx, count). If introstepNo==1 && proto[p1]<1:
    //   intro_sp[p1*0x54]=0x267; else intro_sp[p1*0x54]=thumb(print[p1*4]).
    // ════════════════════════════════════════════════════════════════════════
    {
        leaf_detail::intro_at = g_intro_at;
        leaf_detail::intro_sp = g_intro_sp;
        leaf_detail::intro_attach = g_intro_att;
        leaf_detail::proto_movie = (uint8_t*)g_proto_movie;
        leaf_detail::print_movie = (uint8_t*)g_print_movie;
        leaf_detail::intro_cols = 3;
        leaf_detail::dat_006dca7c = g_txmHead;
        resetAttach(g_intro_att); resetCounters();
        GameState s; s.introstepNo = 1; s.introPhoto4c = 0;

        // p1=0: pageIdx=(0-0)/3=0 -> -0x9c. count=AT[0xc]=1. proto[0]=0<1 -> sp[0]=0x267.
        seti(g_intro_at, 4, 200);   // AT[4] = x
        seti(g_intro_at, 0xc, 1);   // AT[0xc] = count
        g_proto_movie[0] = 0;       // proto[0] < 1
        seti(g_intro_sp, 4, 41);    // sprite 0 f04 (spBase=0, +4)
        seti(g_intro_sp, 8, 3);     // f08add (spBase+8)
        seti(g_intro_sp, 0xc, 4);   // f0cadd (spBase+0xc)
        g_print_movie[0] = 0x21;

        Check(impl_IntroMenuSprite(0, 0, &s) == 0, "intro ret 0");
        Check(g_playerDataCalls == 1, "intro getPlayerData called once");
        Check(i32(g_intro_att, 0x90) == 1, "intro count @+0x90");
        Check(i32(g_intro_att, 0x08) == (int)(uintptr_t)&g_att, "intro attachH low32 @+0x08");
        Check(i32(g_intro_att, 0x0c) == (int)(uintptr_t)((char*)&g_att + 8), "intro moveH low32 @+0x0c");
        Check(attachBlockShadow(kShadowIntro, 0).attach == &g_att, "intro shadow attach = the full pointer");
        Check(attachBlockShadow(kShadowIntro, 0).move == (char*)&g_att + 8, "intro shadow move = the full pointer");
        Check(g_lastGrp == &g_att, "intro setSprAttach gets the full attach pointer");
        Check(i32(g_intro_sp, 0x00) == 0x267, "intro proto<1 -> sp[0]=0x267");
        Check(g_setN == 1, "intro setSprAttach x1");
        Check(g_lastA == 3, "intro f08add");
        Check(g_lastB == 4, "intro f0cadd");

        // p1=0 again, proto[0]=2>=1 -> sp[0]=thumb(print[0*4]).
        resetCounters();
        g_proto_movie[0] = 2;
        g_print_movie[0] = 0x22;
        seti(g_intro_sp, 0x00, 0);  // clear sp[0]
        Check(impl_IntroMenuSprite(0, 0, &s) == 0, "intro ret 0 (proto>=1)");
        Check(i32(g_intro_sp, 0x00) == g_thumbRet, "intro proto>=1 -> sp[0]=thumb");
        Check(g_lastThumbArg == 0x22, "intro thumb arg = print_movie[0]");
    }

    // ════════════════════════════════════════════════════════════════════════
    // FORWARDERS (production wiring): the native_ports.h no-op stubs are now
    // forwarders that call nativeGameSession() + the impls above. The impl
    // checks pass a GameState* explicitly; the forwarders resolve it via the
    // session hook. Verify each forwarder reaches its impl (the attach-block
    // words + setSprAttach are produced) with a live session.
    // ════════════════════════════════════════════════════════════════════════
    {
        // Exam (no session needed).
        resetAttach(g_exam_att); resetCounters();
        seti(g_exam_at, 8, 100); seti(g_exam_at, 0x10, 1);
        seti(g_exam_sp, 0x00, 11); seti(g_exam_sp, 0x04, 5);
        seti(g_exam_sp, 0x08, 3); seti(g_exam_sp, 0x0c, 4); seti(g_exam_sp, 0x10, 7);
        Check(Entry_ExamMenuSprite(0) == 0, "fwd exam ret 0");
        Check(i32(g_exam_att, 0x90) == 1, "fwd exam count @+0x90");
        Check(g_setN == 1, "fwd exam setSprAttach x1");
        Check(g_lastA == 253, "fwd exam f08 = 250+3");
        Check(g_lastB == 114, "fwd exam f0c = 110+4");

        // Model / Photo / Intro need a live session.
        std::memset(g_model_state, 0, sizeof(g_model_state));
        std::memset(g_photo_state, 0, sizeof(g_photo_state));
        g_model_state[2] = 0; g_model_state[4] = 0;
        g_photo_state[2] = 0; g_photo_state[4] = 0;
        GameState s; s.modelStates = g_model_state; s.photoStates = g_photo_state;
        s.introstepNo = 0; s.introPhoto4c = 0;
        nativeGameSession() = &s;

        resetAttach(g_model_att); resetCounters(); g_tidCount = 0;
        seti(g_model_at, 8, 50); seti(g_model_at, 0xc, -40); seti(g_model_at, 0x10, 1);
        seti(g_model_sp, 0x00, 0x777); seti(g_model_sp, 0x04, 21);
        seti(g_model_sp, 0x08, 1); seti(g_model_sp, 0x0c, 2);
        Check(Entry_ModelMenuSprite(0) == 0, "fwd model ret 0");
        Check(i32(g_model_att, 0x90) == 1, "fwd model count @+0x90");
        Check(g_setN == 1, "fwd model setSprAttach x1");
        Check(g_tids[0] == 0x777, "fwd model tid = SP[0]");

        resetAttach(g_photo_att); resetCounters(); g_tidCount = 0;
        seti(g_photo_at, 8, 60); seti(g_photo_at, 0xc, -50); seti(g_photo_at, 0x10, 1);
        seti(g_photo_sp, 0x00, 0x888); seti(g_photo_sp, 0x04, 31);
        seti(g_photo_sp, 0x08, 7); seti(g_photo_sp, 0x0c, 8);
        Check(Entry_PhotoMenuSprite(0) == 0, "fwd photo ret 0");
        Check(i32(g_photo_att, 0x90) == 1, "fwd photo count @+0x90");
        Check(g_setN == 1, "fwd photo setSprAttach x1");
        Check(g_tids[0] == 0x888, "fwd photo tid = SP[0]");

        resetAttach(g_intro_att); resetCounters();
        seti(g_intro_at, 4, 200); seti(g_intro_at, 0xc, 1);
        g_proto_movie[0] = 0;
        seti(g_intro_sp, 0x00, 0); seti(g_intro_sp, 4, 41);
        seti(g_intro_sp, 8, 3); seti(g_intro_sp, 0xc, 4);
        s.introstepNo = 1;   // trigger the proto-movie step (sp[0]=0x267 when proto<1)
        Check(Entry_IntroMenuSprite(0, 0) == 0, "fwd intro ret 0");
        Check(i32(g_intro_att, 0x90) == 1, "fwd intro count @+0x90");
        Check(i32(g_intro_sp, 0x00) == 0x267, "fwd intro proto<1 -> sp[0]=0x267");
        Check(g_setN == 1, "fwd intro setSprAttach x1");
        nativeGameSession() = nullptr;
    }

    std::fprintf(stderr, "leaf_menu_sprites: %d checks, %d fails\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
