// src/graphics/entry_leaf_sprites.h — the Entry_* leaf-menu sprite producers
// (Exam / Model / Photo / Intro), byte-exact ports of the original's per-menu
// sprite builders (the "leaf" menus of the Train Gallery / Encyclopedia hub).
//
// Ported per-function from the Ghidra `dgf` decompiles (Thumb +1 stripped),
// verified against the disassembly. Each port mirrors the decompiled C
// exactly: the shared sprite-layer seams in entry_detail (entry_menu_sprites.h)
// are called through their bindable function pointers; the per-menu data
// tables are host-bound file-statics in leaf_detail below (the
// menu_cmd_detail pattern); the normal TXM head reuses
// menu_cmd_detail::dat_006dca74. An unbound seam is skipped; the model/photo
// state structs (void* in GameState) read 0 when unbound (port-side hygiene).
//
// The no-op placeholders for these functions in native_ports.h are REPLACED
// with forwarders that (for model / photo / intro) read nativeGameSession()
// and call the impls below. The no-ops keep their original int param list;
// the impls take a GameState* for the model/photo state structs and the
// intro tab (introstepNo) / scroll (introPhoto4c) fields.
//
// Attach-block layout (all four menus, 0x94 bytes, 32-bit original layout):
//   +0x00 head[0]   +0x04 head[1]   +0x08 attachH   +0x0c moveH
//   +0x10..0x8f sprites (4 bytes each)   +0x90 count
// attachH / moveH are written as the raw 32-bit words of the original layout
// (+0x08 / +0x0c, the low 32 bits of the host pointers), as the command-menu
// producer (entry_menu_sprites.h) does. On a 64-bit host a full pointer at +0x08
// would be clobbered by the 32-bit moveH word at +0x0c, so the FULL attach /
// move pointers live in the block's shadow row (menu_attach_shadow.h
// attachBlockShadow, one shadow per attach block) and every read-back of the
// attach pointer (the setSprAttach calls) takes it from there. On a 32-bit
// build the shadow holds the same value as the raw word.
//
// Address legend (Thumb +1 stripped):
//   Entry_ExamMenuSprite   0x1f3fd8
//   Entry_ModelMenuSprite  0x1fa6dc
//   Entry_PhotoMenuSprite  0x1faff4
//   Entry_IntroMenuSprite  0x1f4b40

#pragma once

#include <cstddef>
#include <cstdint>

#include "../gamelogic/game_loop.h"   // GameState (modelStates / photoStates / introstepNo / introPhoto4c)
#include "entry_menu_sprites.h"       // entry_detail seams + menu_cmd_detail::RegSprite / dat_006dca74
#include "menu_attach_shadow.h"       // attachBlockShadow: the full-width attach / move pointers of the leaf attach blocks

namespace dgf {

namespace leaf_detail {

// ---- Exam (Entry_ExamMenuSprite 0x1f3fd8) ----
inline uint8_t* exam_attach = nullptr;  // 0x6dcd80 (0x94-byte exam attach block)
inline uint8_t* exam_at     = nullptr;  // 0x6dce14 (_TP_exam_at, stride 0x14)
inline uint8_t* exam_sp     = nullptr;  // 0x6dce18 (_TP_exam_sp, 0xa8/exam, 0x1c/sprite)
inline uint8_t* dat_006dca7c = nullptr; // 0x6dca7c (TXM head: exam / intro-proto)

// ---- Model (Entry_ModelMenuSprite 0x1fa6dc) ----
inline uint8_t* model_attach = nullptr; // 0x6df268 (0x94-byte model attach block)
inline uint8_t* model_at     = nullptr; // 0x6df2fc (_TP_model_at, stride 0x14)
inline uint8_t* model_sp     = nullptr; // 0x6df300 (_TP_model_sp, 0x78/model, 0x18/sprite)
inline uint8_t* train_model  = nullptr; // 0x42f870 (_T_train_model, int[44])

// ---- Photo (Entry_PhotoMenuSprite 0x1faff4) ----
inline uint8_t* photo_attach = nullptr; // 0x6df32c (0x94-byte photo attach block)
inline uint8_t* photo_at     = nullptr; // 0x6df3c0 (_TP_photo_at, stride 0x14)
inline uint8_t* photo_sp     = nullptr; // 0x6df3c4 (_TP_photo_sp, 0x78/photo, 0x18/sprite)
inline uint8_t* train_photo  = nullptr; // 0x42fa20 (_T_train_photo, 0xc-byte records)

// ---- Intro (Entry_IntroMenuSprite 0x1f4b40) ----
inline uint8_t* intro_attach = nullptr; // 0x6dce7c (0x94-byte intro attach block)
inline uint8_t* intro_at     = nullptr; // 0x6dce78 (_T_intro_at, stride 0x10)
inline uint8_t* intro_sp     = nullptr; // 0x6de7ec (_T_intro_sp, 0x54/intro, 0x1c/sprite)
inline int      intro_cols   = 0;       // 0x6dce34 (DAT_006dce34 grid columns)
inline uint8_t* proto_movie  = nullptr; // 0x6de7f0 (_T_proto_movie, int[])
inline uint8_t* print_movie  = nullptr; // 0x42cd78 (_T_print_movie, int[])

// Function-call seams (intro only; host binds to the native_ports.h targets).
using GetPlayerDataFn = void* (*)();          // getPlayerData (0x205b51)
inline GetPlayerDataFn s_getPlayerData = nullptr;
inline void bindGetPlayerData(GetPlayerDataFn f) { s_getPlayerData = f; }

using GetThumbnailFn = int (*)(int);          // movie_libGetThumbnail (0x200191)
inline GetThumbnailFn s_getThumbnail = nullptr;
inline void bindGetThumbnail(GetThumbnailFn f) { s_getThumbnail = f; }

// Null-safe state-word read (model / photo state structs are void* in GameState).
inline int stWord(const void* p, int off) {
    return p ? *reinterpret_cast<const int*>(static_cast<const char*>(p) + off) : 0;
}

}  // namespace leaf_detail

// ============================================================================
// Entry_ExamMenuSprite (0x1f3fd8) — the exam-menu sprite builder.
//
//   count = _TP_exam_at[p1*0x14 + 0x10]; store attach+0x90.
//   attachID(-1, AT[8], 0, count); move(0.2f). For each of count sprites:
//   f04=SP[i*0x1c+4], f28=SP[i*0x1c+0x10]; getTxm(0x6dca7c, SP[i*0x1c]) x3
//   (byte-exact: the exam decompiles call getTxmDatHead three times);
//   f08=300-(txm+2)/2+SP[i*0x1c+8], f0c=0xd2-(txm+4)/2+SP[i*0x1c+0xc];
//   sprite=entrySprite(0,txm,&rs); store attach+0x10+i*4;
//   setSprAttach(attachH,i,spr,f08,f0c).
// ============================================================================
inline int impl_ExamMenuSprite(int p1) {
    namespace ld = leaf_detail;
    if (!ld::exam_at || !ld::exam_attach || !ld::exam_sp) return 0;   // port guard: unbound tables (test env)
    using entry_detail::s_attachId;
    using entry_detail::s_moveSlowdown;
    using entry_detail::s_getTxm;
    using entry_detail::s_entrySprite;
    using entry_detail::s_setAttach;
    menu_cmd_detail::RegSprite rs;
    rs.flags = 0x8000; rs.f04 = 0; rs.f08 = 0; rs.f0c = 0;

    const int row = p1 * 0x94;
    const int atRec = p1 * 0x14;
    const int count = *reinterpret_cast<int*>(ld::exam_at + atRec + 0x10);
    rs.f10 = 0; rs.f14 = 0; rs.f18 = 0; rs.f1c = 0;
    *reinterpret_cast<int*>(ld::exam_attach + row + 0x90) = count;   // count @ +0x90
    rs.f20 = 0x1001; rs.f24 = 0x1001; rs.f28 = 0; rs.f2c = 0;

    const int x = *reinterpret_cast<int*>(ld::exam_at + atRec + 8);
    void* attach = s_attachId ? s_attachId(-1, x, 0, count) : nullptr;
    const int a0 = attach ? *reinterpret_cast<int*>(attach) : 0;
    const int a1 = attach ? reinterpret_cast<int*>(attach)[1] : 0;
    *reinterpret_cast<uint32_t*>(ld::exam_attach + row + 0x08) = (uint32_t)(uintptr_t)attach;   // attachH @ +0x08: the raw 32-bit word
    attachBlockShadow(kShadowExam, row).attach = attach;   // the full host pointer (the setSprAttach read-back below)
    void* moveH = (s_moveSlowdown && attach)
        ? s_moveSlowdown(attach, static_cast<char*>(attach) + 4, a0, a1, 0.2f)
        : nullptr;
    *reinterpret_cast<uint32_t*>(ld::exam_attach + row + 0x0c) = (uint32_t)(uintptr_t)moveH;   // moveH @ +0x0c: the raw 32-bit word
    attachBlockShadow(kShadowExam, row).move = moveH;   // the full host pointer
    const int count2 = *reinterpret_cast<int*>(ld::exam_attach + row + 0x90);   // re-read
    if (count2 > 0) {
        const int spBase = p1 * 0xa8;
        uint8_t* spr = ld::exam_attach + row;
        int i = 0, next;
        do {
            const int off = i * 0x1c;
            rs.f04 = (uint32_t)*reinterpret_cast<int*>(ld::exam_sp + spBase + off + 4);
            rs.f28 = (uint32_t)*reinterpret_cast<int*>(ld::exam_sp + spBase + off + 0x10);
            const int tid = *reinterpret_cast<int*>(ld::exam_sp + spBase + off);
            void* t1 = s_getTxm ? s_getTxm(ld::dat_006dca7c, tid) : nullptr;
            rs.f08 = (uint32_t)((300 - (int)*reinterpret_cast<int16_t*>(static_cast<char*>(t1) + 2) / 2)
                                + *reinterpret_cast<int*>(ld::exam_sp + spBase + off + 8));
            void* t2 = s_getTxm ? s_getTxm(ld::dat_006dca7c, tid) : nullptr;
            rs.f0c = (uint32_t)((0xd2 - (int)*reinterpret_cast<int16_t*>(static_cast<char*>(t2) + 4) / 2)
                                + *reinterpret_cast<int*>(ld::exam_sp + spBase + off + 0xc));
            void* t3 = s_getTxm ? s_getTxm(ld::dat_006dca7c, tid) : nullptr;
            void* sprite = s_entrySprite ? s_entrySprite(nullptr, t3, &rs) : nullptr;
            *reinterpret_cast<uint32_t*>(spr + 0x10) = (uint32_t)(uintptr_t)sprite;
            next = i + 1;
            if (s_setAttach)
                s_setAttach(attachBlockShadow(kShadowExam, row).attach, i, sprite,
                            (int)rs.f08, (int)rs.f0c);
            i = next;
            spr = spr + 4;
        } while (next < *reinterpret_cast<int*>(ld::exam_attach + row + 0x90));
    }
    return 0;
}

// ============================================================================
// Entry_ModelMenuSprite (0x1fa6dc) — the model-menu sprite builder.
//
//   count = _TP_model_at[p1*0x14 + 0x10]; store attach+0x90.
//   attachID(-1, AT[8], AT[0xc], count); move(0.2f). For each of count
//   sprites: f04=SP[i*0x18+4]; if SP[i*0x18]==0 { if latch!=1 {f10=0x20404040,
//   f14=0}; tid=_T_train_model[idx*4]; } else { if latch!=1 {f10=0x80808080,
//   f14=0}; tid=SP[i*0x18]; }; tex=getTxm(dat_006dca74,tid);
//   sprite=entrySprite(0,tex,&rs); store attach+0x10+i*4;
//   setSprAttach(attachH,i,spr,SP[i*0x18+8],SP[i*0x18+0xc]).
//   latch = modelStates+8, idx = modelStates+16 (GameState->modelStates).
// ============================================================================
inline int impl_ModelMenuSprite(int p1, GameState* s) {
    namespace ld = leaf_detail;
    if (!ld::model_at || !ld::model_attach || !ld::model_sp) return 0;   // port guard: unbound tables (test env)
    using entry_detail::s_attachId;
    using entry_detail::s_moveSlowdown;
    using entry_detail::s_getTxm;
    using entry_detail::s_entrySprite;
    using entry_detail::s_setAttach;
    const void* ms = s ? s->modelStates : nullptr;
    menu_cmd_detail::RegSprite rs;
    rs.flags = 0x8000; rs.f04 = 0; rs.f08 = 700; rs.f0c = 0xffffff9c;

    const int row = p1 * 0x94;
    const int atRec = p1 * 0x14;
    const int count = *reinterpret_cast<int*>(ld::model_at + atRec + 0x10);
    rs.f10 = 0; rs.f14 = 0; rs.f18 = 0; rs.f1c = 0;
    *reinterpret_cast<int*>(ld::model_attach + row + 0x90) = count;   // count @ +0x90
    rs.f20 = 0x1001; rs.f24 = 0x1001; rs.f28 = 0; rs.f2c = 0;

    const int x = *reinterpret_cast<int*>(ld::model_at + atRec + 8);
    const int y = *reinterpret_cast<int*>(ld::model_at + atRec + 0xc);
    void* attach = s_attachId ? s_attachId(-1, x, y, count) : nullptr;
    const int a0 = attach ? *reinterpret_cast<int*>(attach) : 0;
    const int a1 = attach ? reinterpret_cast<int*>(attach)[1] : 0;
    *reinterpret_cast<uint32_t*>(ld::model_attach + row + 0x08) = (uint32_t)(uintptr_t)attach;   // attachH @ +0x08: the raw 32-bit word
    attachBlockShadow(kShadowModel, row).attach = attach;   // the full host pointer (the setSprAttach read-back below)
    void* moveH = (s_moveSlowdown && attach)
        ? s_moveSlowdown(attach, static_cast<char*>(attach) + 4, a0, a1, 0.2f)
        : nullptr;
    *reinterpret_cast<uint32_t*>(ld::model_attach + row + 0x0c) = (uint32_t)(uintptr_t)moveH;   // moveH @ +0x0c: the raw 32-bit word
    attachBlockShadow(kShadowModel, row).move = moveH;   // the full host pointer
    if (*reinterpret_cast<int*>(ld::model_attach + row + 0x90) > 0) {
        const int spBase = p1 * 0x78;
        uint8_t* spr = ld::model_attach + row;
        int i = 0, next;
        do {
            const int rec = spBase + i * 0x18;
            rs.f04 = (uint32_t)*reinterpret_cast<int*>(ld::model_sp + rec + 4);
            const int latch = ld::stWord(ms, 8);
            const int idx = ld::stWord(ms, 16);
            int tid;
            if (*reinterpret_cast<int*>(ld::model_sp + rec) == 0) {
                if (latch != 1) { rs.f10 = 0x20404040; rs.f14 = 0; }
                tid = *reinterpret_cast<int*>(ld::train_model + idx * 4);
            } else {
                if (latch != 1) { rs.f10 = 0x80808080; rs.f14 = 0; }
                tid = *reinterpret_cast<int*>(ld::model_sp + rec);
            }
            void* tex = s_getTxm ? s_getTxm(menu_cmd_detail::dat_006dca74, tid) : nullptr;
            void* sprite = s_entrySprite ? s_entrySprite(nullptr, tex, &rs) : nullptr;
            *reinterpret_cast<uint32_t*>(spr + 0x10) = (uint32_t)(uintptr_t)sprite;
            next = i + 1;
            spr = spr + 4;
            if (s_setAttach)
                s_setAttach(attachBlockShadow(kShadowModel, row).attach, i, sprite,
                            *reinterpret_cast<int*>(ld::model_sp + rec + 8),
                            *reinterpret_cast<int*>(ld::model_sp + rec + 0xc));
            i = next;
        } while (next < *reinterpret_cast<int*>(ld::model_attach + row + 0x90));
    }
    return 0;
}

// ============================================================================
// Entry_PhotoMenuSprite (0x1faff4) — the photo-menu sprite builder.
//
//   count = _TP_photo_at[p1*0x14 + 0x10]; store attach+0x90.
//   attachID(-1, AT[8], AT[0xc], count); move(0.2f). For each of count
//   sprites: f04=SP[i*0x18+4]; if SP[i*0x18]==0 { if latch!=1 {f10=0x80808080,
//   f14=0; if (i & ~1)==1 {f10=0x60404040, f14=0};}
//   tid=_T_train_photo[idx*0xc+8]; } else { if latch!=1 {f10=0x80808080, f14=0;
//   if (i & ~1)==1 {f10=0x30404040, f14=0};} tid=SP[i*0x18]; };
//   tex=getTxm(dat_006dca74,tid); sprite=entrySprite(0,tex,&rs);
//   store attach+0x10+i*4; setSprAttach(attachH,i,spr,SP[i*0x18+8],SP[i*0x18+0xc]).
//   latch = photoStates+8, idx = photoStates+16 (GameState->photoStates).
// ============================================================================
inline int impl_PhotoMenuSprite(int p1, GameState* s) {
    namespace ld = leaf_detail;
    if (!ld::photo_at || !ld::photo_attach || !ld::photo_sp) return 0;   // port guard: unbound tables (test env)
    using entry_detail::s_attachId;
    using entry_detail::s_moveSlowdown;
    using entry_detail::s_getTxm;
    using entry_detail::s_entrySprite;
    using entry_detail::s_setAttach;
    const void* ps = s ? s->photoStates : nullptr;
    menu_cmd_detail::RegSprite rs;
    rs.flags = 0x8000; rs.f04 = 0; rs.f08 = 1000; rs.f0c = 0xffffff9c;

    const int row = p1 * 0x94;
    const int atRec = p1 * 0x14;
    const int count = *reinterpret_cast<int*>(ld::photo_at + atRec + 0x10);
    rs.f10 = 0; rs.f14 = 0; rs.f18 = 0; rs.f1c = 0;
    *reinterpret_cast<int*>(ld::photo_attach + row + 0x90) = count;   // count @ +0x90
    rs.f20 = 0x1001; rs.f24 = 0x1001; rs.f28 = 0; rs.f2c = 0;

    const int x = *reinterpret_cast<int*>(ld::photo_at + atRec + 8);
    const int y = *reinterpret_cast<int*>(ld::photo_at + atRec + 0xc);
    void* attach = s_attachId ? s_attachId(-1, x, y, count) : nullptr;
    const int a0 = attach ? *reinterpret_cast<int*>(attach) : 0;
    const int a1 = attach ? reinterpret_cast<int*>(attach)[1] : 0;
    *reinterpret_cast<uint32_t*>(ld::photo_attach + row + 0x08) = (uint32_t)(uintptr_t)attach;   // attachH @ +0x08: the raw 32-bit word
    attachBlockShadow(kShadowPhoto, row).attach = attach;   // the full host pointer (the setSprAttach read-back below)
    void* moveH = (s_moveSlowdown && attach)
        ? s_moveSlowdown(attach, static_cast<char*>(attach) + 4, a0, a1, 0.2f)
        : nullptr;
    *reinterpret_cast<uint32_t*>(ld::photo_attach + row + 0x0c) = (uint32_t)(uintptr_t)moveH;   // moveH @ +0x0c: the raw 32-bit word
    attachBlockShadow(kShadowPhoto, row).move = moveH;   // the full host pointer
    if (*reinterpret_cast<int*>(ld::photo_attach + row + 0x90) > 0) {
        const int spBase = p1 * 0x78;
        uint8_t* spr = ld::photo_attach + row;
        int i = 0, next;
        do {
            const int rec = spBase + i * 0x18;
            rs.f04 = (uint32_t)*reinterpret_cast<int*>(ld::photo_sp + rec + 4);
            const int latch = ld::stWord(ps, 8);
            const int idx = ld::stWord(ps, 16);
            const bool odd = (static_cast<uint32_t>(i) & 0xfffffffeu) == 1u;   // (i & ~1)==1
            int tid;
            if (*reinterpret_cast<int*>(ld::photo_sp + rec) == 0) {
                if (latch != 1) {
                    rs.f10 = 0x80808080; rs.f14 = 0;
                    if (odd) { rs.f10 = 0x60404040; rs.f14 = 0; }
                }
                tid = *reinterpret_cast<int*>(ld::train_photo + idx * 0xc + 8);
            } else {
                if (latch != 1) {
                    rs.f10 = 0x80808080; rs.f14 = 0;
                    if (odd) { rs.f10 = 0x30404040; rs.f14 = 0; }
                }
                tid = *reinterpret_cast<int*>(ld::photo_sp + rec);
            }
            void* tex = s_getTxm ? s_getTxm(menu_cmd_detail::dat_006dca74, tid) : nullptr;
            void* sprite = s_entrySprite ? s_entrySprite(nullptr, tex, &rs) : nullptr;
            *reinterpret_cast<uint32_t*>(spr + 0x10) = (uint32_t)(uintptr_t)sprite;
            next = i + 1;
            spr = spr + 4;
            if (s_setAttach)
                s_setAttach(attachBlockShadow(kShadowPhoto, row).attach, i, sprite,
                            *reinterpret_cast<int*>(ld::photo_sp + rec + 8),
                            *reinterpret_cast<int*>(ld::photo_sp + rec + 0xc));
            i = next;
        } while (next < *reinterpret_cast<int*>(ld::photo_attach + row + 0x90));
    }
    return 0;
}

// ============================================================================
// Entry_IntroMenuSprite (0x1f4b40) — the intro-menu sprite builder.
//
//   (param_2 unused). count = _T_intro_at[p1*0x10 + 0xc]; store attach+0x90.
//   pageIdx = (p1 - introPhoto4c*cols) / cols (signed __aeabi_idiv);
//   1->0xe2, 2->0x260, else -0x9c. attachID(-1, AT[4], pageIdx, count);
//   move(0.2f). If introstepNo==1: if proto_movie[p1]<1 intro_sp[p1*0x54]=0x267
//   else intro_sp[p1*0x54]=movie_libGetThumbnail(print_movie[p1*4]).
//   For each of count sprites: f04=SP[i*0x1c+4]; if (introstepNo==1 &&
//   proto_movie[p1]==1 && i==0) tex=getTxm(0x6dca7c,SP[0]) else
//   tex=getTxm(dat_006dca74,SP[i*0x1c]); sprite=entrySprite(0,tex,&rs);
//   store attach+0x10+i*4; setSprAttach(attachH,i,spr,SP[i*0x1c+8],SP[i*0x1c+0xc]).
//   cols=0x6dce34, introstepNo=0x6dce48 (GameState), introPhoto4c=0x6dce4c
//   (GameState).
// ============================================================================
inline int impl_IntroMenuSprite(int p1, int p2, GameState* s) {
    namespace ld = leaf_detail;
    if (!ld::intro_at || !ld::intro_attach || !ld::intro_sp) return 0;   // port guard: unbound tables (test env)
    using entry_detail::s_attachId;
    using entry_detail::s_moveSlowdown;
    using entry_detail::s_getTxm;
    using entry_detail::s_entrySprite;
    using entry_detail::s_setAttach;
    (void)p2;   // param_2 unused by the decompile
    menu_cmd_detail::RegSprite rs;

    const int row = p1 * 0x94;
    const int atRec = p1 * 0x10;
    if (ld::s_getPlayerData) ld::s_getPlayerData();   // getPlayerData() — side effect
    const int cols = ld::intro_cols;
    const int count = *reinterpret_cast<int*>(ld::intro_at + atRec + 0xc);

    rs.flags = 0x8000; rs.f04 = 0; rs.f08 = 0xffffff9c; rs.f0c = 0xffffff9c;
    *reinterpret_cast<int*>(ld::intro_attach + row + 0x90) = count;   // count @ +0x90
    rs.f10 = 0; rs.f14 = 0; rs.f18 = 0; rs.f1c = 0;
    rs.f20 = 0x1001; rs.f24 = 0x1001; rs.f28 = 0; rs.f2c = 0;

    int pageIdx = (p1 - s->introPhoto4c * cols) / cols;   // __aeabi_idiv
    if (pageIdx == 1) pageIdx = 0xe2;
    else if (pageIdx == 2) pageIdx = 0x260;
    else pageIdx = -0x9c;

    const int x = *reinterpret_cast<int*>(ld::intro_at + atRec + 4);
    void* attach = s_attachId ? s_attachId(-1, x, pageIdx, count) : nullptr;
    const int a0 = attach ? *reinterpret_cast<int*>(attach) : 0;
    const int a1 = attach ? reinterpret_cast<int*>(attach)[1] : 0;
    *reinterpret_cast<uint32_t*>(ld::intro_attach + row + 0x08) = (uint32_t)(uintptr_t)attach;   // attachH @ +0x08: the raw 32-bit word
    attachBlockShadow(kShadowIntro, row).attach = attach;   // the full host pointer (the setSprAttach read-back below)
    void* moveH = (s_moveSlowdown && attach)
        ? s_moveSlowdown(attach, static_cast<char*>(attach) + 4, a0, a1, 0.2f)
        : nullptr;
    *reinterpret_cast<uint32_t*>(ld::intro_attach + row + 0x0c) = (uint32_t)(uintptr_t)moveH;   // moveH @ +0x0c: the raw 32-bit word
    attachBlockShadow(kShadowIntro, row).move = moveH;   // the full host pointer

    if (s->introstepNo == 1) {
        if (*reinterpret_cast<int*>(ld::proto_movie + p1 * 4) < 1) {
            *reinterpret_cast<int*>(ld::intro_sp + p1 * 0x54) = 0x267;   // 615
        } else {
            const int thumb = ld::s_getThumbnail
                ? ld::s_getThumbnail(*reinterpret_cast<int*>(ld::print_movie + p1 * 4))
                : 0;
            *reinterpret_cast<int*>(ld::intro_sp + p1 * 0x54) = thumb;
        }
    }

    if (*reinterpret_cast<int*>(ld::intro_attach + row + 0x90) > 0) {
        const int spBase = p1 * 0x54;
        uint8_t* local_60 = ld::intro_attach + row;
        int i = 0, next;
        do {
            rs.f04 = (uint32_t)*reinterpret_cast<int*>(ld::intro_sp + spBase + i * 0x1c + 4);
            void* sprite;
            if (s->introstepNo == 1 && *reinterpret_cast<int*>(ld::proto_movie + p1 * 4) == 1 && i == 0) {
                void* tex = s_getTxm
                    ? s_getTxm(ld::dat_006dca7c, *reinterpret_cast<int*>(ld::intro_sp + spBase))
                    : nullptr;
                sprite = s_entrySprite ? s_entrySprite(nullptr, tex, &rs) : nullptr;
                *reinterpret_cast<uint32_t*>(local_60 + 0x10) = (uint32_t)(uintptr_t)sprite;
                // (the original reloads the word it just stored; the host keeps the full
                // pointer in `sprite` — an 8-byte read of the 32-bit slot would take the
                // next slot's word as the high half)
            } else {
                void* tex = s_getTxm
                    ? s_getTxm(menu_cmd_detail::dat_006dca74, *reinterpret_cast<int*>(ld::intro_sp + spBase + i * 0x1c))
                    : nullptr;
                sprite = s_entrySprite ? s_entrySprite(nullptr, tex, &rs) : nullptr;
                *reinterpret_cast<uint32_t*>(local_60 + 0x10) = (uint32_t)(uintptr_t)sprite;
            }
            local_60 = local_60 + 4;
            next = i + 1;
            const int rec = spBase + i * 0x1c;
            if (s_setAttach)
                s_setAttach(attachBlockShadow(kShadowIntro, row).attach, i, sprite,
                            *reinterpret_cast<int*>(ld::intro_sp + rec + 8),
                            *reinterpret_cast<int*>(ld::intro_sp + rec + 0xc));
            i = next;
        } while (next < *reinterpret_cast<int*>(ld::intro_attach + row + 0x90));
    }
    return 0;
}

}  // namespace dgf
