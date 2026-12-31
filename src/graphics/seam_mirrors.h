// src/graphics/seam_mirrors.h - W5 seam-mirror bindings (the bind wave's host
// wiring). The 71 report-only BOUND graphics stubs (native_ports.h) forward to
// the byte-exact impl_* ports in this directory; those ports read/write
// process-global state through null-guarded inline slot seams. Until the slots
// were bound here, every call was a guarded no-op. This header provides the
// host-side mirrors (file-static inline storage, one instance per process) and
// the single bindGfxSeamMirrors() that assigns the slots. The impl headers are
// NOT edited - only their existing inline slots are assigned.
//
// Spec: local/research/gfx_bind_wave_wiring_report.md (W5 tables + "Recommendation
// for the seam wave"). Groups, in the report's recommendation order:
//   1. map-train mirror (0x6d89e8)   -> setMapTrain per-frame call becomes live
//   2. title Frm mirror (0x6d7400)   -> the title/cursor family + initTitle
//   3. menu entry-table mirrors      -> the Allmenu_* / Destroy_* / pause family
//   4. kanjiSys mirror + task bind   -> the kanji family + the __prockanji task
//   5. map-bank family               -> LEFT UNBOUND (map-bank loader adoption
//                                       is the prerequisite, not a slot; see below)
//   6. run-end free family           -> call sites at the clean-room run-end
//
// 32-bit armhf is the source of truth: every 32-bit pointer the original stores
// round-trips exactly (uintptr_t == 32 bits); the 64-bit test builds bind the
// same inline slots with low-4GB fixtures in their own TUs (separate binaries,
// no conflict).
#pragma once

#include <cstdint>
#include <cstdlib>  // ::rand (the 0x17c340 PLT rand seam)
#ifndef _WIN32
#include <sys/mman.h>  // ::mmap (the low-4GB pool wrappers below)
#endif

// The seam-owning impl headers.
#include "set_map_train.h"
#include "title_cursor_anim.h"
#include "allmenu_arrow_psmove.h"
#include "allmenu_arrow_stmove.h"
#include "allmenu_arrow_inmove.h"
#include "allmenu_arrow_pomove.h"
#include "allmenu_arrow_moveloop.h"
#include "allmenu_arrow_enmove.h"
#include "init_kanji.h"
#include "prockanji.h"
#include "search_kanji_offset.h"  // searchKanjiOffset (0x1e24ec) byte-exact port
#include "font_trans_image.h"  // FontTransImage (0x1e2224) byte-exact port
#include "win_close.h"  // WinClose (0x195b80) byte-exact port
#include "free_pdb.h"
#include "free_pdb_ctl.h"
#include "map_free.h"  // mapfree_detail::s_winClose (the WinClose seam)
#include "free_car_event_tbl.h"
#include "free_se_all.h"
#include "free_spr_attach.h"

// The stub targets + the game session (nativeGameSession).
#include "../gamelogic/native_ports.h"
// The engine task API (the __prockanji spawn keeps the original token/args).
#include "../engine/task_scheduler.h"

namespace dgf {

// ─── Mirror storage (file-static inline; one instance per process) ──────────
namespace gfxseam_detail {

// ── GROUP 1: the map train (set_map_train.h / init_map_train.h) ─────────────
// 0x6d89e8 - the map train (rail-train) _riltrain INSTANCE. The original
// mTrainAddr pointer slot (the session's mTrainAddr field) holds the address
// of this instance (the original's initMapTrain allocated it at run start);
// the clean room's gfx::riltrainInstances() 3-train "other train" array
// (0x6d618 ff.) is a separate thing. trainSysPtr (+0x54, the car-array token)
// stays 0 - the clean room owns no map-train car model (map-bank loader not
// adopted) - so the car-event walk guards out at 0x1ecf76; the route/onoff
// latch still runs against live session state.
inline gfx::RilTrain mapTrainMirror = {};
// 0x6d89f0 - ev_exec: 32-slot event-tag-token array (read + written by
// setMapTrain's car walk). No session equivalent - file-static mirror.
inline int32_t evExecMirror[32] = {};
// 0x42c4a8 - CSWTCH_4449: 4-entry switch-brightness table (rodata in the
// original; the values were never extracted - zero here). Inert until
// s_setBriTrainRgbA is bound (it never fires while trainSysPtr is 0).
inline int32_t cswtchMirror[4] = {};

// ── GROUP 2: the title/cursor Frm (title_cursor_anim.h) ─────────────────────
// 0x6d7400 - the ONE shared process-global the five title/cursor drivers read
// and write (frame counters, sprite pointers, goFunc). Struct = Frm (defined
// in title_cursor_anim.h).
inline tc_anim_detail::Frm titleFrmMirror = {};

// ── GROUP 3: the all-menu arrow family (six allmenu_arrow_*.h) ──────────────
// 0x6f32f0 - command_attach: row stride 0x94 bytes; word +0xc of each row is
// the move-record pointer. The family resolves the rows through the host-width
// shadow menuAttachShadow() (menu_attach_shadow.h, filled by the builders
// Entry_MenuCommandSprite_0 / Entry_MenuArrowSprite), not through a raw mirror:
// the raw 32-bit row words cannot hold a 64-bit host pointer. The row index is
// entry+i and entry comes from the zeroed entry table (always 0 today); the
// original's row count is unextracted rodata.
// 0x616918 - menu_entrytable: 8-byte rows; word 0 = the row count (the
// original rodata value was never extracted; 0 rows -> the row index the
// drivers compute is always 0). 16 rows of headroom.
inline int32_t menuEntrytableMirror[16] = {};
// 0x6f5874 - the pmenufunc 4-word block (ps/st systems: [0]=yAdd [1]=xAdd
// [2]=yMul [3]=xMul; rodata in the original, values unextracted -> zero).
inline int32_t pmenufunc5874Mirror[4] = {};
// 0x6f05874 - the pmenufunc0 4-word block (in/po/move/en systems; same role).
inline int32_t pmenufunc0Mirror[4] = {};
// 0x6f59f0 - the rand cursor 2-word block (st system; runtime rand values ->
// zero).
inline int32_t randCursor59f0Mirror[2] = {};
// 0x6f059f0 - the rand cursor 2-word block (in system; runtime rand values ->
// zero).
inline int32_t randCursor0Mirror[2] = {};
// 0x6f059bc - the Pomove static-y word (runtime state -> zero).
inline int32_t pomoveYMirror[1] = {};

// ── GROUP 4: the kanji engine (init_kanji.h / prockanji.h) ──────────────────
// 0x6d6548 - kanjiSys (= permanentword_txm): TXM head +0x00, CLUT +0x10,
// kmBuff +0x50, kmBuff_end +0x54, win +0x58, pack +0x5c, tag words +0x60..6c,
// kmBuff_search +0x88, tempwordChk[] +0x90..+0x161 (0xd2 B). 0x180 covers the
// largest offset used (+0x161) with headroom.
inline uint8_t kanjiSysMirror[0x180] = {};
// 0x5c8998 - tempword_txm: TXM head half +0x08..0x0f, CLUT +0x10..+0x2f.
inline uint8_t tempwordTxmMirror[0x50] = {};
// 0x6c834c - the ZBUF_PSM word (the clean room has no ZBUF_PSM concept -> 0).
inline uint32_t zbufPsmMirror = 0;

// ── GROUP 6: the run-end free family (no session-lifetime mirrors) ──────────
// 0x6d7378..0x6d7384 - the four 32-bit car-event counts (the clean room never
// allocates the four car-event arrays, so the zero-initialized mirror is the
// host stand-in; freeCarEventTbl nulls counts it does not allocate).
inline uint32_t carEventCntMirror[4] = {};
// 0x6d7388..0x6d7394 - the four car-event array pointers (XfreeN'd, then
// nulled; all zero -> the frees are no-ops).
inline void* carEventArrMirror[4] = {};
// 0x6ec118 - sprattachmax (the pool count; 0 -> the loop skips).
inline int32_t sprattachMaxMirror = 0;
// 0x6ec11c - the sprattach pool pointer (null -> XfreeN is a no-op).
inline void* sprattachPoolMirror = nullptr;

}  // namespace gfxseam_detail

// ─── The __prockanji task spawn (step 2d) ───────────────────────────────────
// Original: ttStartTask(0x2d, __prockanji, 0, 0x2000, 0x85) - issued INSIDE
// initKanji (0x1e1edc..0x1ef0) with the __prockanji entry (0x1e1b11). The
// clean-room executor dispatches task functions INLINE with no yield
// primitive (engine s_updaterSetup's case-0 calls taskFn() to completion), so
// the infinite for(;;) body (impl_prockanji) must never be registered as the
// task function - it would wedge frame 1. The ONE-PASS body (one iteration of
// the original's do-while loop, ending in its own ttDelayTask) is registered
// instead; the seam boundary adapts the body while the token (0x2d) and
// arguments (0, 0x2000, 0x85) stay the original's. NEVER call impl_prockanji
// from the frame loop.
inline void spawnProckanjiTask() {
    engine::ttStartTask(0x2d, &prockanji_detail::one_pass, 0, 0x2000, 0x85);
}

// ─── bindGfxSeamMirrors() - the single host wiring point ────────────────────
// Called ONCE at boot, after the game session exists (main.cpp, before the
// frame loop). Assign-only: every target is an existing inline slot in the
// impl headers; the impl headers themselves are never edited.
inline void bindGfxSeamMirrors() {
    namespace gs = gfxseam_detail;
    namespace mt = setmaptrain_detail;
    namespace ta = tc_anim_detail;
    namespace aps = allmenu_arrow_psmove_detail;
    namespace ast = allmenu_arrow_stmove_detail;
    namespace ain = allmenuarrowinmove_detail;
    namespace apo = allmenuarrowpomove_detail;
    namespace amv = allmenuarrowmoveloop_detail;
    namespace aen = allmenuarrowenmove_detail;
    namespace ik = init_kanji_detail;
    namespace pk = prockanji_detail;
    namespace fp = free_pdb_detail;
    namespace fpc = free_pdb_ctl_detail;
    namespace fce = free_car_event_tbl_detail;
    namespace fse = free_se_all_detail;
    namespace fsa = free_spr_attach_detail;
    namespace mtx = menu_texmap_detail;
    namespace tb = texture_brightness_detail;

    // ── GROUP 1: the map train (set_map_train.h) ────────────────────────────
    // The 10 data seams -> live session fields where an equivalent exists,
    // file-static mirrors otherwise. The seven function seams (setMainMapMode /
    // checkSReplay / getGameMode / onRilTrain / offRilTrain / checkEventListUse
    // / setBriTrainRgbA) stay UNBOUND: the clean-room equivalents operate on
    // clean-room state with different signatures (see the report's W5
    // setMapTrain row - the mirror + the per-frame call is this wave's scope).
    if (auto* s = nativeGameSession()) {
        // 0x6d89e8 - the mTrainAddr pointer slot: the session field IS the
        // original's slot (the 0x1eca89 getMapTrainAddr mirror); seed it to
        // the map-train instance only when the clean room has not allocated
        // its own (the original's initMapTrain does this at run start).
        if (s->mTrainAddr == nullptr) s->mTrainAddr = &gs::mapTrainMirror;
        // 0x6d89e8 - feeds impl_setMapTrain's `mTrain = *mTrainAddr` (0x1ece7c).
        mt::p_mTrainAddr = reinterpret_cast<gfx::RilTrain**>(&s->mTrainAddr);
        // 0x6d89ec - the rail-train on/off latch the state machine writes
        // (0x1ecf62 ff.); the session field is the original's mirror.
        mt::p_onoffFlg = reinterpret_cast<int32_t*>(&s->onoffFlg);
        // 0x6f0434 - _RunRoutePos (route id + dist word) -> the session's
        // route.position (identical int32+float layout), latched to the
        // mirror train's route0RouteID/route0Dist (0x1ece80).
        mt::p_runRoutePos = reinterpret_cast<const int32_t*>(&s->route.position);
        // 0x6f0450 - _RunMove (float speed) -> the session's train.runMove,
        // absf'd into the mirror train's speed (0x1ecf2c).
        mt::p_runMove = &s->train.runMove;
        // 0x6d74cc - GameCondition (bit-19 gate, 0x1eceb0) -> the session
        // field the engine's state machine maintains.
        mt::p_gameCondition =
            reinterpret_cast<const int32_t*>(&s->gameCondition);
        // 0x6d55dc - ViewType (the vt<9 onoff selector, 0x1ecef4) -> the
        // session's native view-type field.
        mt::p_viewType = reinterpret_cast<const int32_t*>(&s->viewTypeNative);
        // 0x6ec1f0 - _RunPos (the car-walk compare base, 0x1ecf94) -> the
        // session's running-position field (game_loop.h:472).
        mt::p_runPos = &s->runPos;
        // 0x6f0458 - _RunDir (+1/-1; the event-token stride, 0x1ed044) -> the
        // session's run-direction field.
        mt::p_runDir = reinterpret_cast<const int32_t*>(&s->train.runDir);
    }
    // 0x6d89f0 - the 32-slot event array the car walk reads/writes (no session
    // equivalent -> file-static mirror).
    mt::p_evExec = gs::evExecMirror;
    // 0x42c4a8 - the 4-entry switch-brightness table the event pass feeds
    // (rodata stand-in; zero until the values are extracted).
    mt::p_cswtch = gs::cswtchMirror;

    // ── GROUP 2: the title/cursor Frm (title_cursor_anim.h:97) ──────────────
    // 0x6d7400 - the ONE shared Frm all five title/cursor drivers use; the
    // binding makes the already-live initTitle call + the 7 title-family
    // stubs effective (the clean-room title-flow routing is a separate
    // decision - report line 137). The math/SE sub-seams (0x1b1ba4 / 0x17bfec
    // / 0x20185c) stay unbound: they degrade to 0.0f/skip and are porting
    // seams, not process-global mirrors.
    ta::p_frm = &gs::titleFrmMirror;

    // ── GROUP 3: the all-menu arrow family (six headers, ALL of them) ───────
    // Every header's MMenu_Gettop seam (0x219c44) -> the native_ports.h stub
    // (returns 0 - the clean room's current top-index behaviour). The seam's
    // `int` return vs the stub's `unsigned int` is ABI-identical on 32-bit
    // armhf, hence the reinterpret_cast.
    aps::bindMenuGettop(reinterpret_cast<aps::MenuGettopFn>(&dgf::MMenu_Gettop));
    ast::bindMenuGettop(reinterpret_cast<ast::MenuGettopFn>(&dgf::MMenu_Gettop));
    ain::bindMenuGettop(reinterpret_cast<ain::MenuGettopFn>(&dgf::MMenu_Gettop));
    apo::bindMenuGettop(reinterpret_cast<apo::MenuGettopFn>(&dgf::MMenu_Gettop));
    amv::bindMenuGettop(reinterpret_cast<amv::MenuGettopFn>(&dgf::MMenu_Gettop));
    aen::bindMenuGettop(reinterpret_cast<aen::MenuGettopFn>(&dgf::MMenu_Gettop));

    // ps/st system (0x6f5874 pmenufunc, 0x6f59f0 randCursor):
    // (0x6f32f0 command_attach: the move-record writes (dstA/dstB, tgtX /
    // tgtY / done) resolve the rows through menuAttachShadow(), no seam.)
    // 0x616918 - menu_entrytable (8-byte rows; w0 row count = 0).
    aps::p_menuEntrytable = reinterpret_cast<uint8_t*>(gs::menuEntrytableMirror);
    // 0x6f5874 - the pmenufunc 4-word addend/multiplier block.
    aps::p_pmenufunc = gs::pmenufunc5874Mirror;
    // 0x6f59f0 - the st-system rand cursor pair (runtime values -> zero).
    ast::p_randCursor = gs::randCursor59f0Mirror;
    // 0x616918 / 0x6f5874 - the same originals as the ps system.
    ast::p_menuEntrytable = reinterpret_cast<uint8_t*>(gs::menuEntrytableMirror);
    ast::p_pmenufunc = gs::pmenufunc5874Mirror;

    // in/po/move/en system (0x6f05874 pmenufunc0, 0x6f059f0 randCursor):
    // 0x616918 - entry = menu_entrytable[type] (the row index into
    // command_attach, 0x21eada ff.).
    ain::p_menuEntrytable = gs::menuEntrytableMirror;
    apo::p_menuEntrytable = gs::menuEntrytableMirror;
    amv::p_menuEntrytable = gs::menuEntrytableMirror;
    aen::p_menuEntrytable = gs::menuEntrytableMirror;
    // (0x6f32f0 - item(i) = command_attach row +0xc (0x21eb0c ff.): resolved
    // through menuAttachShadow() by row index, no seam.)
    // 0x6f05874 - the pmenufunc0 4-word addend/multiplier block.
    ain::p_pmenufunc0 = gs::pmenufunc0Mirror;
    apo::p_pmenufunc0 = gs::pmenufunc0Mirror;
    amv::p_pmenufunc0 = gs::pmenufunc0Mirror;
    aen::p_pmenufunc0 = gs::pmenufunc0Mirror;
    // 0x6f059f0 - the in-system rand cursor pair (runtime values -> zero).
    ain::p_randCursor = gs::randCursor0Mirror;
    // 0x6f059bc - the Pomove static-y word (runtime state -> zero).
    apo::p_pomoveY = gs::pomoveYMirror;
    // 0x17c340 - the PLT rand the in-system xoff jitter uses (r1 % 2).
    ain::bindRand(&::rand);

    // ── GROUP 4: the kanji engine (init_kanji.h + prockanji.h) ──────────────
    // The 19 callee seams: the 8 that have a native_ports.h (or clean-room
    // live) target are bound; the 11 WinLib/TxmLib render functions have no
    // ported target and stay unbound (the impl null-guards and skips them).
    // 0x1acf90 - CdBuffLoadFile ("2 kanjibase" / "2 kanjipack" file loads,
    // 0x1e1c82 ff.) -> the native forwarder over the CD queue.
    ik::bindCdBuffLoadFile(
        reinterpret_cast<ik::CdBuffLoadFileFn>(&CdBuffLoadFile));
    // 0x1b1d90 - DatGetTag (the tag array of the loaded pack, 0x1e1d42) -> the
    // native tag reader.
    ik::bindDatGetTag(reinterpret_cast<ik::DatGetTagFn>(&DatGetTag));
    // 0x1978bc - GetALTexture (the permanentword_txm lookup, 0x1e1e44) -> the
    // native texture-map stub.
    ik::bindGetALTexture(reinterpret_cast<ik::GetALTextureFn>(&GetALTexture));
    // 0x1ad340 - XfreeN (the kanjibase handle free, 0x1e1e70) -> the real
    // free+null (exact signature match).
    ik::bindXfreeN(&XfreeN);
    // 0x1ad2d8 - XmallocAlign (the 0x50-byte glyph-slot pool alloc,
    // 0x1e1e76) -> the MAP_32BIT low-4GB wrapper: the kanjiSys mirror stores
    // 32-bit pointers, so on 64-bit hosts the pool must live below 4GB;
    // other platforms fall through to the aligned-alloc wrapper.
    ik::bindXmallocAlign(+[](uint32_t n, const char* name, uint32_t align) -> void* {
#if defined(__x86_64__) && (defined(__linux__) || defined(__APPLE__))  // macOS x86_64 (Rosetta, pagezero-less link): MAP_32BIT works
        (void)name; (void)align;
        void* p = ::mmap(nullptr, n, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
        if (p != MAP_FAILED) return p;
#elif defined(_WIN32)
        // Windows has no MAP_32BIT: the sub-4GB arena (see low4gb.h). The
        // malloc fallback below would return a >4GB pointer and the 32-bit
        // kanjiSys stores would truncate it.
        (void)name;
        if (void* w = dgf::low4gb::alloc(n, align)) return w;
#elif defined(__aarch64__) && defined(__linux__)
        // aarch64 has no MAP_32BIT, but the kanjiSys mirror still stores
        // 32-bit pointers (asPtr round-trips only below 4GB). Reserve one
        // fixed sub-4GB region and bump-allocate the pool from it. The pool
        // is a single persistent alloc (freed via XfreeN only at shutdown,
        // same contract as the x86_64 MAP_32BIT path).
        (void)name;
        static uint8_t* lo = nullptr;
        static size_t off = 0;
        static const size_t cap = 0x20000000;  // 512 MB at 0x04000000
        if (!lo) {
            lo = static_cast<uint8_t*>(::mmap((void*)0x04000000, cap,
                                              PROT_READ | PROT_WRITE,
                                              MAP_PRIVATE | MAP_ANONYMOUS |
                                              MAP_FIXED_NOREPLACE, -1, 0));
            if (lo == MAP_FAILED) lo = nullptr;
        }
        if (lo) {
            const size_t a = (align < 8) ? 8 : align;
            off = (off + a - 1) / a * a;
            if (off + n <= cap) {
                void* p = lo + off;
                off += n;
                return p;
            }
        }
#endif
        return XmallocAlign(n, const_cast<char*>(name), static_cast<int>(align));
    });
    // 0x1e2351 - initKanjiSys (initKanjiOffsetTable, 0x1e1ed8) -> the native
    // kanji pack-layout parse (exact signature match).
    ik::bindInitKanjiSys(&initKanjiSys);
    // 0x198e1c - ttDelayTask(1) (0x1e1d8c): no native_ports.h stub (the AALib
    // delay was never ported) - the clean-room live equivalent IS the AALib
    // yield (engine::alYield, production = the demo-player state update).
    ik::bindttDelayTask(&engine::alYield);
    // 0x198d88 - ttStartTask (the __prockanji spawn, 0x1e1edc) -> a no-op
    // stub with the seam's exact void(int, void*, int, int, int) prototype.
    // (The real spawn is spawnProckanjiTask(), called from main.cpp step 2d.
    // The former binding reinterpret_cast the engine's int(int, void(*)(), int,
    // int, int) ttStartTask onto the seam's type — a distinct function type
    // through a reinterpret_cast, and one that registered whatever body the
    // seam's p_prockanjiTask carries (the infinite impl_prockanji) as a live
    // task instead of staying the no-op placeholder this seam documents.)
    ik::bindttStartTask(+[](int, void*, int, int, int) { });
    // 0x6d6548 - the kanjiSys block (see the storage comments above).
    ik::p_kanjiSys = gs::kanjiSysMirror;
    // 0x5c8998 - the tempword_txm block.
    ik::p_tempwordTxm = gs::tempwordTxmMirror;
    // 0x6c834c - the ZBUF_PSM word (the clean room has no ZBUF_PSM -> 0).
    ik::p_zbufPsm = &gs::zbufPsmMirror;
    // The __prockanji entry (0x1e1b11): the seam keeps the ORIGINAL entry for
    // fidelity - impl_initKanji's ttStartTask call passes it (to the no-op
    // stub above). The LIVE body is the one-pass adapter in spawnProckanjiTask.
    ik::p_prockanjiTask = reinterpret_cast<void*>(&impl_prockanji);

    // prockanji_detail: the one-pass body the spawn registers needs the same
    // kanjiSys (pool pointers at +0x50/+0x54) + the same two callees.
    // 0x6d6548 - the same block (one_pass reads kmBuff/kmBuff_end from it).
    pk::p_kanjiSys = gs::kanjiSysMirror;
    // 0x198e1c - the end-of-pass ttDelayTask(1) (0x1e1cc6).
    pk::bindttDelayTask(&engine::alYield);
    // 0x1978bc - GetALTexture for the per-slot texture lookup (0x1e1c16 ff.).
    pk::bindGetALTexture(
        reinterpret_cast<pk::GetALTextureFn>(&GetALTexture));
    // 0x1e24ec - searchKanjiOffset (the kanji-table offset binary search),
    // ported byte-exact (search_kanji_offset.h). The rodata char-class tables
    // + the kanjiSys table-pointer/count blocks are host-bindable seams
    // (bindKanjiRoData / bindKanjiTables); unbound -> the search returns -1.
    pk::bindSearchKanjiOffset(&searchKanjiOffset);
    // 0x1e2224 - FontTransImage (the kanji-glyph image transform), ported
    // byte-exact (font_trans_image.h). The ALTexture vtable methods (rect
    // getters, per-pixel draw, flush) + the kanjiSys CLUT table are
    // host-bindable seams (bindFontTransImageSeams / bindKanjiClutTable).
    pk::bindFontTransImage(
        reinterpret_cast<pk::FontTransImageFn>(&fontTransImage));
    // 0x195b80 - WinClose (the window teardown: window-list null, _WindowNum
    // decrement, the opcode-1 destroy DALScreenCommand, Xfree), ported
    // byte-exact (win_close.h). The window list/count are host-bindable mirrors
    // (bindWindowList). Bound to both the free_pdb_ctl and map_free seams.
    fpc::bindWinClose(reinterpret_cast<fpc::WinCloseFn>(&winClose));
    mapfree_detail::bindWinClose(reinterpret_cast<mapfree_detail::WinCloseFn>(&winClose));
    // LEFT UNBOUND in prockanji: s_WinAddTexFlushF (0x19637c - unported),
    // 48-byte draw table is unextracted rodata; the impl zero-fills its local
    // - only reachable through non-empty slots, which do not exist until the
    // kanji text path is adopted).

    // ── GROUP 5: the map-bank family (MapInit/MapSet/readMapMain/
    //    __maptxm/__unmaptxm/mapTxmDat/freeTxmTrans/clearFrameBufferRGB24/
    //    trInitRotMatrix) ────────────────────────────────────────────────────
    // LEFT UNBOUND: no slot maps to existing host state - the prerequisite is
    // the map-bank loader adoption (the 0x6dca7c txm package, the 0x6e2584
    // pdbctl pool, the bank tables), which is not a seam binding. Every seam
    // in those impl headers stays null; the impls guard out as no-ops.

    // ── GROUP 6: the run-end free family ────────────────────────────────────
    // 0x1acca8 - CdCancelQueueFileByID (both freePdb paths, 0x2055dc/0x2055ea,
    // and freePdbCtl's pool walk, 0x204e30 ff.) -> the native CD-queue cancel.
    fp::bindCdCancelQueueFileByID(
        reinterpret_cast<fp::CdCancelQueueFileByIDFn>(&CdCancelQueueFileByID));
    fpc::bindCdCancelQueueFileByID(
        reinterpret_cast<fpc::CdCancelQueueFileByIDFn>(&CdCancelQueueFileByID));
    // LEFT UNBOUND in freePdbCtl: s_winClose (0x195b80 - no native WinClose
    // stub), p_pdbPool (0x6e2584 - the clean room owns no 128-slot _pdbctl
    // pool yet), p_hTex (0x6e3d84 - no clean-room Htex equivalent).
    // LEFT UNBOUND in freePdb: the pdb handle itself - the clean room owns no
    // _pdbctl block yet (the call site is deferred; the seam above is bound so
    // the forwarder is live the moment a handle exists).

    // 0x1ad341 - XfreeN in the car-event-table teardown (the four array frees,
    // 0x1e5962 ff.) -> the real free+null (exact signature match).
    fce::bindXfreeN(&XfreeN);
    // 0x6d7378/7c/80/84 - the four 32-bit car-event counts (zeroed mirror).
    fce::p_carStartCnt = &gs::carEventCntMirror[0];
    fce::p_carWinkCnt = &gs::carEventCntMirror[1];
    fce::p_carStopCnt = &gs::carEventCntMirror[2];
    fce::p_carStopSigCnt = &gs::carEventCntMirror[3];
    // 0x6d7388/8c/90/94 - the four array pointers (zeroed -> the frees are
    // no-ops, exactly as in the original after a prior free).
    fce::p_carStartArr = &gs::carEventArrMirror[0];
    fce::p_carWinkArr = &gs::carEventArrMirror[1];
    fce::p_carStopArr = &gs::carEventArrMirror[2];
    fce::p_carStopSigArr = &gs::carEventArrMirror[3];

    // 0x1ad341 - XfreeN in the SE teardown (bound for completeness; unreachable
    // while p_seBase is null - the clean room owns no 0x6ec0a4 SE layout, so
    // p_seBase stays UNBOUND and impl_freeSeAll returns immediately).
    fse::bindXfreeN(&XfreeN);

    // 0x1ad341 - XfreeN in the sprite-attach teardown (0x20d88c) -> the real
    // free+null; 0x6ec118/0x6ec11c - the count + pool (zeroed mirror -> the
    // loop skips, the pool free is a no-op, the count store lands).
    fsa::bindXfreeN(&XfreeN);
    fsa::p_sprattachmax = &gs::sprattachMaxMirror;
    fsa::p_sprattach = &gs::sprattachPoolMirror;

    // ── GROUP 7: the 2026-09-11 port families (menu_texmap.h +
    //    texture_brightness.h + car_light_funcs.h) ─────────────────────────
    // The cut-over [REVISIT] (reviewed 2026-09-12) ports read these process-global blocks through
    // null-guarded inline slots. Bound to the SAME host mirrors the arrow
    // family + kanji engine already use (0x6f32f0 / 0x6f5874 / 0x6d6548):
    // the zero-initialized mirrors mean the ports no-op exactly as when
    // unbound, and they activate unchanged once the CD/menu loaders populate
    // the mirrors.
    // (0x6f32f0 - command_attach (row stride 0x94) - MMenu_Incommand resolves
    // the row through menuAttachShadow() by row index, no seam.)
    // 0x6f5874 - the ps/st pmenufunc 4-word block - MMenu_Incommand.
    mtx::bindPmenufunc(reinterpret_cast<uint8_t*>(gs::pmenufunc5874Mirror));
    // 0x6d6548 - the kanjiSys block (pool pointers at +0x50/+0x54) - chgKRGB.
    tb::bindKanjiSys(gs::kanjiSysMirror);
    // LEFT UNBOUND: menu_texmap_detail::p_menuwk (MMenu_Close) - the mmenu.h
    // menuwk() mirror has a 0xc raw-global-vs-view offset discrepancy (the
    // original's MMenu_Close operates on the 0x6f2b08 raw global; the mirror
    // is the _menuwk view, state_fn +0x40 vs the original's +0x4c); binding
    // would write the close stores to the wrong fields. p_gn_denkon
    // (MMenu_Gettop) - no reimpl session field (the Den-controller word has
    // no clean-room mirror). car_light_detail::p_rspLight (0x5bc5f8 recLight)
    // - no RegSprite mirror (the dispbright mirror is the adjacent 0x5bc628
    // recBright); the car_light state/mode logic works, the sprite draws
    // no-op. All three null-guard to the original's safe no-op path.
}

}  // namespace dgf
