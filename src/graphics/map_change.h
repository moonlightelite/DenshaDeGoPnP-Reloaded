// src/graphics/map_change.h — the byte-exact port of Map_Change (0x1ee195),
// the stage-change map/anim driver: it frees the CURRENT map resources
// (Map_Free(0) — the map_free_2.h function), yields 10 times (the global
// ALYield function pointer @ 0x733458), and — only when the read-stage data
// row differs from CurrentStage (0x6d8b28) — walks the new stage's +0x4c
// archive-name list, CreateTry'ing each archive, polling the reader's progress
// (vtbl[0x38], the `(progress & 0xff000000) == 0x40000000` gate), and for a
// READY archive loading its textures (CreateTry per texID, the imp's
// vtbl[0x70](imp, 1), into MapTexList with the emplace-vs-direct-store
// branch). An UNREADY archive is parked in MapAar (0x6d8b2c) and the walk
// moves on to the next name. The tail (always) deletes the event/station/
// taikou tables, Xcalloc's a fresh ReadMapData from the "8 MAPDAT" size and
// memcpy's it FROM ReadMapData_Next, does the same for ReadAnimData from
// "8 ANIMDAT" (skipped iff GetStageAnimDatFile() == -1), points
// ReadMapDataP/ReadAnimDataP at the _Next slots, XfreeN's both _Next slots,
// clears MapDataID/AnimDataID, and calls setMapData().
//
// Source of truth: Ghidra program `dgf` — Map_Change @ 0x1ee195 (Thumb; the
// disassembly lists the entry at 0x1ee194, 151 instructions, body to
// 0x1ee312). Raw disassembly (GROUND TRUTH), verified
// instruction-by-instruction:
//
//   001ee194: push {r4,r5,r6,r7,r8,r9,lr}
//   001ee198: movs r0, #0x0           r0 = 0 (Map_Free's argument)
//   001ee19a: movw r5, #0x3458       ┐
//   001ee1a2: movt r5, #0x73         │ r5 = 0x733458 (&ALYield global fn ptr)
//   001ee1a0: movs r4, #0xa           r4 = 10 (yield countdown)
//   001ee19e: sub sp, #0xc            3 local words (tex local at sp+0)
//   001ee1a6: bl 0x001edc7c           Map_Free(0)
//   001ee1aa: ldr r3, [r5,#0x0]       r3 = *0x733458 (ALYield fn ptr)  ┐ loop
//   001ee1ac: blx r3                  ALYield()                        │ x10
//   001ee1ae: subs r4, #0x1                                         ┘
//   001ee1b0: bne 0x001ee1aa
//   001ee1b2: movw r5, #0x8b00       ┐
//   001ee1b6: movt r5, #0x6d         │ r5 = 0x6d8b00 (state block base)
//   001ee1ba: bl 0x001a0e4c           r0 = getReadStageDataAddr()
//   001ee1be: ldr r3, [r5,#0x28]      r3 = CurrentStage (0x6d8b28, row ptr)
//   001ee1c0: cmp r0, r3
//   001ee1c2: beq 0x001ee268          stage unchanged → tail
//   001ee1c4: ldr r3, [r0,#0x4c]      r3 = stageData->archiveList (+0x4c)
//   001ee1c6: ldr r0, [r3,#0x0]       r0 = list[0] (first archive name)
//   001ee1c8: cmp r0, #0x0
//   001ee1ca: beq 0x001ee268          empty list → tail
//   001ee1cc: mov r8, r3              r8 = list iterator
//   001ee1ce: mov r7, r5              r7 = 0x6d8b00 (state base copy)
//   001ee1d0: b 0x001ee1dc            → process_archive
//
//   ; ── progress-NOT-ready path: park the record, take the NEXT name ──
//   001ee1d2: str r6, [r5,#0x2c]      MapAar (0x6d8b2c) = readerRec
//   001ee1d4: ldr.w r0, [r8,#0x4]!    r0 = *(r8+4); r8 += 4 (writeback)
//   001ee1d8: cmp r0, #0x0
//   001ee1da: beq 0x001ee268          list exhausted → tail
//
//   process_archive (001ee1dc):
//   001ee1dc: bl 0x002d51b0           r0 = ALArchiveImp::CreateTry(name)
//   001ee1e0: ldr r6, [r0,#0x30]      r6 = wrapper->readerRec (+0x30)
//   001ee1e2: mov r4, r0              r4 = wrapper
//   001ee1e4: cmp r6, #0x0
//   001ee1e6: beq.w 0x001ee30a        no record yet → init path
//
//   ; ── progress check ──
//   001ee1ea: ldr r0, [r6,#0x4]       r0 = readerRec->reader (+4)
//   001ee1ec: movs r1, #0x0           arg1 = 0
//   001ee1ee: ldr r3, [r0,#0x0]       r3 = reader->vtbl
//   001ee1f0: ldr r3, [r3,#0x38]      r3 = vtbl[0x38] (slot 14)
//   001ee1f2: blx r3                  r0 = reader->vtbl[0x38](reader, 0)
//   001ee1f4: and r0, r0, #0xff000000
//   001ee1f8: cmp.w r0, #0x40000000   gate: (progress & 0xff000000) == 0x40000000
//   001ee1fc: it eq
//   001ee1fe: mov.eq r4, #0x0         ready: texIdx = 0
//   001ee200: bne 0x001ee1d2          not ready → park + next name
//   001ee202: b 0x001ee230            ready → texture loop
//
//   ; ── texture init path (the tex at +0x40 was null after CreateTry) ──
//   001ee204: ldr r3, [r0,#0x0]       r3 = texWrapper->vtbl (r0 = r9)
//   001ee206: ldr r3, [r3,#0x0]       r3 = vtbl[0]
//   001ee208: blx r3                  texWrapper->vtbl[0]()
//   001ee20a: ldr.w r3, [r9,#0x40]    r3 = texWrapper->tex (+0x40) re-read
//
//   ; ── texture use ──
//   001ee20e: ldr r0, [r3,#0x4]       r0 = tex->imp (+4)  [the +0x70 RECEIVER]
//   001ee210: movs r1, #0x1           arg1 = 1
//   001ee212: str r3, [sp,#0x0]       local_tex (sp+0) = tex
//   001ee214: ldr r3, [r0,#0x0]       r3 = imp->vtbl
//   001ee216: ldr r3, [r3,#0x70]      r3 = vtbl[0x70] (slot 28)
//   001ee218: blx r3                  imp->vtbl[0x70](imp, 1)
//   001ee21a: ldr r3, [r5,#0x34]      r3 = MapTexList.end (0x6d8b34)
//   001ee21c: ldr r2, [r5,#0x38]      r2 = MapTexList.capacity (0x6d8b38)
//   001ee21e: cmp r3, r2
//   001ee220: beq 0x001ee300          end == capacity → emplace path
//
//   ; ── direct-store branch ──
//   001ee222: ldr r2, [sp,#0x0]       r2 = local_tex
//   001ee224: cbz r3, 0x001ee22a      end == null → skip the store
//   001ee226: str r2, [r3,#0x0]       *end = tex
//   001ee228: ldr r3, [r7,#0x34]      r3 = end (re-read; unchanged)
//   001ee22a: adds r3, #0x4           r3 = end + 4 (one 32-bit element)
//   001ee22c: str r3, [r5,#0x34]      MapTexList.end = end + 4
//
//   ; ── increment + loop check ──
//   001ee22e: adds r4, #0x1           texIdx++
//   001ee230: ldr r0, [r6,#0x4]       r0 = reader
//   001ee232: ldr r3, [r0,#0x0]       r3 = reader->vtbl
//   001ee234: ldr r3, [r3,#0x40]      r3 = vtbl[0x40] (slot 16)
//   001ee236: blx r3                  r0 = reader->vtbl[0x40](reader) = count
//   001ee238: cmp r4, r0              texIdx < count?
//   001ee23a: mov r1, r4              arg1 = texIdx
//   001ee23c: bcs 0x001ee258          texIdx >= count → texture loop done
//
//   ; ── next texture ──
//   001ee23e: ldr r0, [r6,#0x4]       r0 = reader
//   001ee240: ldr r3, [r0,#0x0]       r3 = reader->vtbl
//   001ee242: ldr r3, [r3,#0x38]      r3 = vtbl[0x38] (slot 14)
//   001ee244: blx r3                  r0 = reader->vtbl[0x38](reader, texIdx)
//   001ee246: bic r0, r0, #0xff000000 r0 = texID & 0x00ffffff
//   001ee24a: bl 0x0029a130           r0 = ALTextureImp::CreateTry(texID)
//   001ee24e: ldr r3, [r0,#0x40]      r3 = texWrapper->tex (+0x40)
//   001ee250: mov r9, r0              r9 = texWrapper
//   001ee252: cmp r3, #0x0
//   001ee254: bne 0x001ee20e          tex ready → use
//   001ee256: b 0x001ee204            tex null → init path
//
//   ; ── texture loop done ──
//   001ee258: ldr r3, [r6,#0x0]       r3 = readerRec->vtbl
//   001ee25a: mov r0, r6              r0 = readerRec
//   001ee25c: ldr r3, [r3,#0x8]       r3 = vtbl[0x8] (slot 2)
//   001ee25e: blx r3                  readerRec->vtbl[0x8](readerRec, texIdx)
//   001ee260: ldr.w r0, [r8,#0x4]!    r0 = *(r8+4); r8 += 4 (writeback)
//   001ee264: cmp r0, #0x0
//   001ee266: bne 0x001ee1dc          next name non-null → process_archive
//   ; (null → falls into the tail)
//
//   tail (001ee268):
//   001ee268: bl 0x001c1f28           trEvDeleteEventTable()
//   001ee26c: bl 0x0020ed50           trStDeleteMainStationTable()
//   001ee270: bl 0x001bf0f4           freeTaikouList()
//   001ee274: bl 0x001a0f68           r0 = GetStageMapDatFile()
//   001ee278: bl 0x001ac998           r0 = CdGetFileSize(mapFile)
//   001ee27c: movw r1, #0xc54c       ┐
//   001ee282: movt r1, #0x42         │ r1 = 0x42c54c = "8 MAPDAT" (verified
//                                    │   hexdump: 38 20 4d 41 50 44 41 54 00)
//   001ee280: movs r2, #0x0           arg2 = 0
//   001ee286: movw r4, #0x8b00       ┐
//   001ee294: movt r4, #0x6d         │ r4 = 0x6d8b00 (state base; r4 reused)
//   001ee28a: bl 0x001ad248           r0 = Xcalloc(size, "8 MAPDAT", 0)
//   001ee28e: ldr r7, [r5,#0x14]      r7 = ReadMapData_Next (0x6d8b14)
//   001ee290: mov r6, r0              r6 = fresh map buffer
//   001ee292: str r0, [r5,#0x8]       ReadMapData (0x6d8b08) = fresh map buffer
//   001ee298: bl 0x001a0f68           r0 = GetStageMapDatFile()  [2nd fetch]
//   001ee29c: bl 0x001ac998           r0 = CdGetFileSize(mapFile) [2nd fetch]
//   001ee2a0: mov r1, r7              src = ReadMapData_Next
//   001ee2a2: mov r2, r0              size = re-fetched
//   001ee2a4: mov r0, r6              dst = fresh map buffer
//   001ee2a6: blx 0x0017bdb8          memcpy(dst, src, size)
//   001ee2aa: bl 0x001a0f88           r0 = GetStageAnimDatFile()
//   001ee2ae: adds r3, r0, #0x1       r3 = animFile + 1
//   001ee2b0: mov r6, r0              r6 = animFile
//   001ee2b2: beq 0x001ee2dc          animFile == 0xffffffff (absent) → skip
//   001ee2b4: bl 0x001ac998           r0 = CdGetFileSize(animFile)
//   001ee2b8: movw r1, #0xc558       ┐
//   001ee2be: movt r1, #0x42         │ r1 = 0x42c558 = "8 ANIMDAT" (verified
//                                    │   hexdump: 38 20 41 4e 49 4d 44 41 54 00)
//   001ee2bc: movs r2, #0x0           arg2 = 0
//   001ee2c2: bl 0x001ad248           r0 = Xcalloc(size, "8 ANIMDAT", 0)
//   001ee2c6: mov r7, r0              r7 = fresh anim buffer
//   001ee2c8: mov r0, r6              r0 = animFile (held; NO 2nd file fetch)
//   001ee2ca: ldr r6, [r4,#0x10]      r6 = ReadAnimData_Next (0x6d8b10)
//   001ee2cc: str r7, [r4,#0xc]       ReadAnimData (0x6d8b0c) = fresh anim buffer
//   001ee2ce: bl 0x001ac998           r0 = CdGetFileSize(animFile) [2nd fetch]
//   001ee2d2: mov r1, r6              src = ReadAnimData_Next
//   001ee2d4: mov r2, r0              size = re-fetched
//   001ee2d6: mov r0, r7              dst = fresh anim buffer
//   001ee2d8: blx 0x0017bdb8          memcpy(dst, src, size)
//
//   ; ── after the anim block (or its skip) ──
//   001ee2dc: ldr r3, [0x001ee314]    r3 = 0x6d8b14 (&ReadMapData_Next)
//   001ee2de: subs r2, r3, #0x4       r2 = 0x6d8b10 (&ReadAnimData_Next)
//   001ee2e0: mov r0, r3              r0 = &ReadMapData_Next
//   001ee2e2: str r3, [r5,#0x1c]      ReadMapDataP (0x6d8b1c) = &ReadMapData_Next
//   001ee2e4: str r2, [r5,#0x18]      ReadAnimDataP (0x6d8b18) = &ReadAnimData_Next
//   001ee2e6: bl 0x001ad340           XfreeN(&ReadMapData_Next)   [DIRECT]
//   001ee2ea: ldr r0, [r5,#0x18]      r0 = ReadAnimDataP (slot value)
//   001ee2ec: bl 0x001ad340           XfreeN(ReadAnimDataP)       [VIA THE SLOT]
//   001ee2f0: movs r3, #0x0
//   001ee2f2: str r3, [r5,#0x20]      MapDataID (0x6d8b20) = 0
//   001ee2f4: str r3, [r5,#0x24]      AnimDataID (0x6d8b24) = 0
//   001ee2f6: bl 0x001ed7e8           setMapData()
//   001ee2fa: add sp, #0xc
//   001ee2fc: pop.w {r4,r5,r6,r7,r8,r9,pc}
//
//   ; ── emplace path (jump target) ──
//   001ee300: ldr r0, [0x001ee318]    r0 = 0x6d8b30 (&MapTexList.start)
//   001ee302: mov r1, sp              r1 = &local_tex
//   001ee304: bl 0x001ee32c           std::vector::_M_emplace_back_aux(&vec, &tex)
//   001ee308: b 0x001ee22e            → texIdx++
//
//   ; ── archive init path (jump target) ──
//   001ee30a: ldr r3, [r0,#0x0]       r3 = wrapper->vtbl (r0 = r4 = wrapper)
//   001ee30c: ldr r3, [r3,#0x0]       r3 = vtbl[0]
//   001ee30e: blx r3                  wrapper->vtbl[0]()
//   001ee310: ldr r6, [r4,#0x30]      r6 = wrapper->readerRec re-read
//   001ee312: b 0x001ee1ea            → progress check
//
// Literal pool (verified hexdump at 0x1ee314): 0x1ee314 = 0x006d8b14
// (&ReadMapData_Next); 0x1ee318 = 0x006d8b30 (&MapTexList.start).
//
// ── Decompiler traps (disasm above is the ground truth) ─────────────────────
// 1. The prologue's FIRST call is Map_Free(0) (0x1ee1a6, bl 0x1edc7c — the
//    map_free_2.h function) BEFORE the 10-iteration ALYield loop. The
//    decompiler renders it `Map_Free(0);` between `iVar10 = 10;` and the
//    do-while — the call is real and precedes the yields.
// 2. The 10-iteration ALYield loop (r4 = 10; loop: ldr r3,[0x733458]; blx r3;
//    r4--; bne) is an exact 10-call sequence — not an abstraction.
// 3. The per-texture id is masked: `bic r0, r0, #0xff000000` (0x1ee246) —
//    the texID handed to ALTextureImp::CreateTry is the raw vtbl[0x38] result
//    with the TOP BYTE CLEARED (the reader's high byte is a flag word).
// 4. The +0x70 call's receiver is [tex+4] — the imp (0x1ee20e `ldr r0,[r3,#4]`),
//    NOT the texture wrapper and NOT the archive wrapper.
// 5. The progress gate is the bitwise `(progress & 0xff000000) == 0x40000000`
//    (0x1ee1f4/f8) — the same gate Map_Read uses; it is NOT a float compare
//    (the decompiler's float rendering is a misread of the and/cmp pair).
// 6. The memcpy SIZE is RE-FETCHED: a SECOND GetStageMapDatFile +
//    CdGetFileSize (0x1ee298/9c) for the map copy, and a SECOND CdGetFileSize
//    (0x1ee2ce, on the HELD animFile — no second GetStageAnimDatFile) for the
//    anim copy. The Xcalloc sizes are NOT reused.
// 7. The two XfreeN targets are the DIRECT address 0x6d8b14 (&ReadMapData_Next)
//    and the ReadAnimDataP SLOT VALUE (0x1ee2ea `ldr r0,[r5,#0x18]`) — the
//    second is passed from the slot, not recomputed.
// 8. The emplace branch (end == capacity, 0x1ee220) passes r0 = 0x6d8b30
//    (&MapTexList.start) and r1 = sp (&local_tex); the direct-store branch
//    stores *end only when end != null (0x1ee224 cbz) and ALWAYS advances end
//    by one element (0x1ee22a).
// 9. The Xcalloc name strings are movw/movt char* literals — VERIFIED by
//    hexdump: 0x42c54c = "8 MAPDAT\0", 0x42c558 = "8 ANIMDAT\0".
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   struct @ 0x6d8b00 (r5 base):
//     +0x08  0x6d8b08  ReadMapData         ptr  — written by the tail (fresh map buf)
//     +0x0c  0x6d8b0c  ReadAnimData        ptr  — written by the tail (fresh anim buf)
//     +0x10  0x6d8b10  ReadAnimData_Next   ptr  — memcpy SRC (anim), XfreeN target
//     +0x14  0x6d8b14  ReadMapData_Next    ptr  — memcpy SRC (map), XfreeN target
//     +0x18  0x6d8b18  ReadAnimDataP       ptr  — tail: = &ReadAnimData_Next
//     +0x1c  0x6d8b1c  ReadMapDataP        ptr  — tail: = &ReadMapData_Next
//     +0x20  0x6d8b20  MapDataID           u32  — tail: = 0
//     +0x24  0x6d8b24  AnimDataID          u32  — tail: = 0
//     +0x28  0x6d8b28  CurrentStage        ptr  — the current DGF_StageDataTable
//                                                 row pointer (compared against
//                                                 getReadStageDataAddr(); the
//                                                 same word map_free_2.h nulls)
//     +0x2c  0x6d8b2c  MapAar              ptr  — parked readerRec of the last
//                                                 progress-NOT-ready archive
//     +0x30  0x6d8b30  MapTexList.start    ptr  — first texture element
//     +0x34  0x6d8b34  MapTexList.end      ptr  — one past the last element
//     +0x38  0x6d8b38  MapTexList.capacity ptr  — one past the buffer
//   0x733458  ALYield                   fn-ptr global — loaded + blx'd x10
//
// The data handles (ReadMapData / ReadAnimData / *_Next) are 32-bit heap
// pointers in the original; in the 64-bit host they are host pointers
// (void*). The ReadMapDataP / ReadAnimDataP slots hold 32-bit ADDRESSES
// (0x6d8b10/0x6d8b14 in the tail) in the original; in the host they hold
// host pointers to the mirror handle words. The port writes the host mirror
// address into the slot and passes the slot value to the second XfreeN.
//
// ── Callee side-effects (verified against their disassembly) ────────────────
//   Map_Free(0) @ 0x1edc7c (the map_free_2.h function, 75 instrs): selects the
//   CURRENT slot pair, XfreeN's both current data handles, nulls the 10 fields
//   (ReadMapData, MapDataID, AnimDataID, CurrentStage + the six 0x6f0xxx data
//   fields), destroys MapAar (vtbl[2]) and every MapTexList element (vtbl[2]),
//   and collapses MapTexList.end = start. OPAQUE to this port (a seam): the
//   port only sequences the call with r0 = 0.
//   CdGetFileSize(fileID) @ 0x1ac998: 32-bit file size (the absent/invalid
//   id returns 0 in the host fixture; the original returns whatever the
//   queue record says — the port does not inspect it).
//   Xcalloc(size, name, align) @ 0x1ad248: zeroed allocation tagged with the
//   format name ("8 MAPDAT" / "8 ANIMDAT"); the host's native_ports.h
//   signature is void* Xcalloc(unsigned int n, char*, int).
//   XfreeN(void** p) @ 0x1ad340: frees and nulls *p when non-zero (the
//   map_free.h / map_free_2.h convention).
//   The virtual calls (vtbl[0]/[0x38]/[0x40]/[0x70]/[0x8]) dispatch on the
//   host objects' vtables — the test binds recording-fixture vtables (the
//   dal_model.h convention).
//
// ── Porting conventions (matching map_cancel.h / map_free_2.h) ──────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * The sub-calls are SEAMS — bindable function pointers. The host binds
//    them to the real native_ports.h targets; the byte-exact test binds
//    recording fixtures. An unbound seam is skipped (the original always
//    calls; the bindings are the port's wiring). Value-returning seams yield
//    their null/zero identity when unbound (the map_set.h convention).
//  * The 11 process-globals + the ALYield fn-ptr global are SEAMS: file-static
//    inline slot pointers the host binds to the real mirrors and the test
//    binds to fixtures.
//  * The MapTexList elements are 4-byte texture pointers in the original; on
//    the host they are 8-byte void*, so the end-pointer advance (the original
//    +4) is one host element (+sizeof(void*)) — the same convention as
//    map_free_2.h's element walk.
//
// ── UNBOUND in the host (not a live renderer) ───────────────────────────────
// The stub dgf::Map_Change() in native_ports.h is replaced by a forwarder to
// impl_Map_Change at integration; the seams are bound there (the real
// Map_Free / ALYield slot / getReadStageDataAddr / ALArchiveImp::CreateTry /
// ALTextureImp::CreateTry / emplace_back / trEvDeleteEventTable /
// trStDeleteMainStationTable / freeTaikouList / GetStageMapDatFile /
// CdGetFileSize / Xcalloc / memcpy / GetStageAnimDatFile / XfreeN / setMapData
// in native_ports.h, and the session mirrors for the globals). Until then the
// byte-exact test (tests/map_change_test.cpp) is the only consumer; it
// supplies a recording fixture for every seam.

#pragma once

#include <cstddef>
#include <cstdint>

#include "object_exec.h"   // gfx::VFuncO (the vtable dispatch helper)
#include "al_texture.h"    // gfx::al::{TexResult, ALTexture, ALTextureImp}
#include "ptr_width.h"

namespace dgf {

namespace mapchange_detail {

// ── The stage data record (DGF_StageDataTable row, the fields Map_Change ───
// ── touches) ────────────────────────────────────────────────────────────────
// getReadStageDataAddr() returns a row pointer; the tail compares it against
// CurrentStage (0x6d8b28, the same row-pointer word map_free_2.h nulls) and
// the walk reads ONLY the archive-name list at +0x4c.
struct ReadStageData {
    // +0x00..+0x48 — opaque to Map_Change (no other reads exist in the body).
    const char* const* archiveList;  // @+0x4c in the original — the
                                     // NUL-terminated archive-name array
};

// ── The archive objects (32-bit offsets in comments; logical 64-bit view) ───
// ALArchiveImp::CreateTry(name) result (the archive wrapper):
struct ALArchiveWrapper {
    const void* vtable;     // @0x00 (the init call at slot 0)
    void*       readerRec;  // @+0x30 in the original — the reader record
                            // (null until the vtbl[0] init runs)
};

// The reader record (wrapper->readerRec):
struct ALArchiveReaderRec {
    const void* vtable;   // @0x00 (the post-loop call at slot 2 = +0x8)
    void*       reader;   // @+0x04 in the original — the reader object
};

// The reader (readerRec->reader):
struct ALArchiveReader {
    const void* vtable;   // @0x00 — progress/texID at slot 14 (0x38/4),
                          //     count at slot 16 (0x40/4)
};

// ── The MapTexList record (32-bit offsets in comments; 64-bit re-impl) ──────
// @ 0x6d8b30 (start) / 0x6d8b34 (end) / 0x6d8b38 (capacity): a pointer triple
// over an array of texture (T0) pointers. In the original (32-bit) the
// elements are 4-byte pointers and end advances by +4 per element; on the
// host the elements are 8-byte void* (the map_free_2.h convention).
struct MapTexList {
    void* start;   // @0x6d8b30 (32-bit: +0x30 from the 0x6d8b00 base)
    void* end;     // @0x6d8b34 (32-bit: +0x34)
    void* cap;     // @0x6d8b38 (32-bit: +0x38)
};
static_assert(offsetof(MapTexList, start) == 0x0,
              "MapTexList.start offset drift");
static_assert(offsetof(MapTexList, end) == kPtr,
              "MapTexList.end @ kPtr offset drift");
static_assert(offsetof(MapTexList, cap) == 2 * kPtr,
              "MapTexList.cap @ 2*kPtr offset drift");
static_assert(sizeof(MapTexList) == 3 * kPtr,
              "MapTexList is exactly three host pointers (3*kPtr)");

// ── Function seams (original addresses, exact call shapes) ──────────────────
// Map_Free(int p) @ 0x1edc7c — the map_free_2.h function (impl_Map_Free);
// Map_Change calls it with r0 = 0 to free the CURRENT map resources.
using MapFreeFn = void (*)(int p);
inline MapFreeFn s_mapFree = nullptr;                    // 0x1edc7c
inline void bindMapFree(MapFreeFn f) { s_mapFree = f; }

// ALYield — the GLOBAL FUNCTION POINTER at 0x733458 (the original loads
// *0x733458 and blx's it). Modeled as a bindable slot pointer: the host binds
// the real global's address; the test binds a fixture slot. The 10 calls are
// null-guarded (unbound slot OR null slot value → skipped).
inline void (**p_alyield)() = nullptr;                  // 0x733458
inline void bindAlyield(void (**slot)()) { p_alyield = slot; }

// getReadStageDataAddr() @ 0x1a0e4c — the read-stage DGF_StageDataTable row
// pointer (compared against CurrentStage; its +0x4c archive list is walked).
using GetReadStageDataAddrFn = ReadStageData* (*)(void);
inline GetReadStageDataAddrFn s_getReadStageDataAddr = nullptr;  // 0x1a0e4c
inline void bindGetReadStageDataAddr(GetReadStageDataAddrFn f) {
    s_getReadStageDataAddr = f;
}

// ALArchiveImp::CreateTry(const char* name) @ 0x2d51b0 — create/look up the
// archive by name; returns the wrapper (readerRec null until its vtbl[0]).
using ALArchiveCreateTryFn = ALArchiveWrapper* (*)(const char* name);
inline ALArchiveCreateTryFn s_alArchiveCreateTry = nullptr;     // 0x2d51b0
inline void bindALArchiveCreateTry(ALArchiveCreateTryFn f) {
    s_alArchiveCreateTry = f;
}

// ALTextureImp::CreateTry(uint32 texID) @ 0x29a130 — the stream-tied texture
// loader (the al_texture.h convention); returns the TexResult whose texture
// (T0) is at +0x40 (may be null → the vtbl[0] lazy load).
using ALTextureCreateTryFn = gfx::al::TexResult* (*)(uint32_t texID);
inline ALTextureCreateTryFn s_alTextureCreateTry = nullptr;     // 0x29a130
inline void bindALTextureCreateTry(ALTextureCreateTryFn f) {
    s_alTextureCreateTry = f;
}

// std::vector<_M_emplace_back_aux @ 0x1ee32c — called with r0 = 0x6d8b30
// (&MapTexList.start — the vector address) and r1 = sp (&local_tex — the
// value to emplace). The seam takes the vector address + the tex word address.
using EmplaceBackFn = void (*)(MapTexList* vec, void* texAddr);
inline EmplaceBackFn s_emplaceBack = nullptr;                  // 0x1ee32c
inline void bindEmplaceBack(EmplaceBackFn f) { s_emplaceBack = f; }

// trEvDeleteEventTable() @ 0x1c1f28 — deletes the event table.
using VoidFn = void (*)(void);
inline VoidFn s_trEvDeleteEventTable = nullptr;                 // 0x1c1f28
inline void bindTrEvDeleteEventTable(VoidFn f) { s_trEvDeleteEventTable = f; }

// trStDeleteMainStationTable() @ 0x20ed50 — deletes the main-station table.
inline VoidFn s_trStDeleteMainStationTable = nullptr;           // 0x20ed50
inline void bindTrStDeleteMainStationTable(VoidFn f) {
    s_trStDeleteMainStationTable = f;
}

// freeTaikouList() @ 0x1bf0f4 — frees the taikou list.
inline VoidFn s_freeTaikouList = nullptr;                       // 0x1bf0f4
inline void bindFreeTaikouList(VoidFn f) { s_freeTaikouList = f; }

// GetStageMapDatFile() @ 0x1a0f68 — the stage's map.dat file id (int; -1 ==
// absent in the host fixture convention). Called TWICE in the tail (the
// memcpy size is re-fetched, not cached from the Xcalloc call).
using GetStageMapDatFileFn = int32_t (*)(void);
inline GetStageMapDatFileFn s_getStageMapDatFile = nullptr;     // 0x1a0f68
inline void bindGetStageMapDatFile(GetStageMapDatFileFn f) {
    s_getStageMapDatFile = f;
}

// GetStageAnimDatFile() @ 0x1a0f88 — the stage's anim.dat file id (int;
// -1 == absent; the 0x1ee2ae/2b2 `adds r3,r0,#1; beq` gates on it).
using GetStageAnimDatFileFn = int32_t (*)(void);
inline GetStageAnimDatFileFn s_getStageAnimDatFile = nullptr;   // 0x1a0f88
inline void bindGetStageAnimDatFile(GetStageAnimDatFileFn f) {
    s_getStageAnimDatFile = f;
}

// CdGetFileSize(fileID) @ 0x1ac998 — the 32-bit file size. Called TWICE per
// copied file (the Xcalloc size AND the memcpy size).
using CdGetFileSizeFn = uint32_t (*)(int32_t fileID);
inline CdGetFileSizeFn s_cdGetFileSize = nullptr;              // 0x1ac998
inline void bindCdGetFileSize(CdGetFileSizeFn f) { s_cdGetFileSize = f; }

// Xcalloc(size, name, align) @ 0x1ad248 — zeroed allocation tagged with the
// format name. The exact name strings (VERIFIED by hexdump at 0x42c54c /
// 0x42c558): "8 MAPDAT" and "8 ANIMDAT". The host's native_ports.h signature
// is void* Xcalloc(unsigned int n, char*, int).
using XcallocFn = void* (*)(uint32_t size, const char* name, int32_t align);
inline XcallocFn s_xcalloc = nullptr;                          // 0x1ad248
inline void bindXcalloc(XcallocFn f) { s_xcalloc = f; }

// memcpy(dst, src, size) @ 0x17bdb8 — the binary's memcpy wrapper (blx).
// Called TWICE (map then anim); the size is the RE-FETCHED CdGetFileSize.
using MemCpyFn = void* (*)(void* dst, const void* src, uint32_t size);
inline MemCpyFn s_memCpy = nullptr;                             // 0x17bdb8
inline void bindMemCpy(MemCpyFn f) { s_memCpy = f; }

// XfreeN(void** p) @ 0x1ad340 — frees and nulls *p when non-zero.
using XfreeNFn = void (*)(void** p);
inline XfreeNFn s_xfreeN = nullptr;                             // 0x1ad340
inline void bindXfreeN(XfreeNFn f) { s_xfreeN = f; }

// setMapData() @ 0x1ed7e9 (the set_map_data.h function, impl_SetMapData) —
// the FINAL call of the tail.
inline VoidFn s_setMapData = nullptr;                           // 0x1ed7e8
inline void bindSetMapData(VoidFn f) { s_setMapData = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// The four data handles are host pointers (32-bit heap pointers in the original).
inline void**    p_readMapData      = nullptr;       // 0x6d8b08
inline void**    p_readAnimData     = nullptr;       // 0x6d8b0c
inline void**    p_readAnimDataNext = nullptr;       // 0x6d8b10
inline void**    p_readMapDataNext  = nullptr;       // 0x6d8b14
// The two pointer slots hold a host pointer to the active handle word.
inline void**    p_readAnimDataP    = nullptr;       // 0x6d8b18
inline void**    p_readMapDataP     = nullptr;       // 0x6d8b1c
inline uint32_t* p_mapDataID        = nullptr;       // 0x6d8b20
inline uint32_t* p_animDataID       = nullptr;       // 0x6d8b24
// CurrentStage — the current DGF_StageDataTable ROW POINTER (compared against
// getReadStageDataAddr() at 0x1ee1c0). The same word map_free_2.h nulls
// (there it is typed int32_t* because Map_Free only stores 0 to it).
inline void**    p_currentStage     = nullptr;       // 0x6d8b28
// MapAar — the parked readerRec of the last progress-NOT-ready archive
// (the vtable object map_free_2.h later destroys via vtbl[2]).
inline void**    p_mapAar           = nullptr;       // 0x6d8b2c
// The MapTexList triple (start/end/capacity at 0x6d8b30/34/38).
inline MapTexList* p_mapTexList     = nullptr;       // 0x6d8b30

}  // namespace mapchange_detail

// ── Map_Change (0x1ee195) — the byte-exact port ─────────────────────────────
// Original: void Map_Change(void) — it reads/writes only process-globals, so
// the impl takes no parameters (the native_ports.h forwarder calls
// impl_Map_Change() as-is).
inline void impl_Map_Change() {
    namespace mcd = mapchange_detail;

    // ── Step 0: Map_Free(0) ─────────────────────────────────────────────────
    // 0x1ee198: r0 = 0; 0x1ee1a6: bl 0x1edc7c (BEFORE the ALYield loop).
    if (mcd::s_mapFree) mcd::s_mapFree(0);

    // ── Step 1: the 10-iteration ALYield loop ───────────────────────────────
    // 0x1ee1a0: r4 = 10; loop (0x1ee1aa-1b0): r3 = *0x733458; blx r3; r4--;
    // bne. Exactly 10 calls; an unbound/null slot skips each (the original
    // always loads + blx's — the binding is the port's wiring).
    for (int r4 = 10; r4 != 0; --r4)
        if (mcd::p_alyield && *mcd::p_alyield) (*mcd::p_alyield)();

    // ── Step 2: the stage comparison ────────────────────────────────────────
    // 0x1ee1ba: r0 = getReadStageDataAddr(); 0x1ee1be: r3 = CurrentStage;
    // 0x1ee1c0: cmp; 0x1ee1c2: beq → tail (stage unchanged).
    mcd::ReadStageData* stage =
        mcd::s_getReadStageDataAddr ? mcd::s_getReadStageDataAddr() : nullptr;
    void* current = mcd::p_currentStage ? *mcd::p_currentStage : nullptr;

    if (stage != current) {
        // 0x1ee1c4: r3 = stage->archiveList (+0x4c); 0x1ee1c6: r0 = list[0];
        // 0x1ee1c8/ca: null list/name → tail.
        const char* const* list = stage ? stage->archiveList : nullptr;
        const char* name = list ? *list : nullptr;
        if (name) {
            const char* const* it = list;   // 0x1ee1cc: r8 = list iterator
            for (;;) {
                // ── process_archive (0x1ee1dc) ───────────────────────────────
                // 0x1ee1dc: r0 = ALArchiveImp::CreateTry(name).
                mcd::ALArchiveWrapper* wrapper =
                    mcd::s_alArchiveCreateTry ? mcd::s_alArchiveCreateTry(name)
                                              : nullptr;
                // 0x1ee1e0: r6 = wrapper->readerRec (+0x30); 0x1ee1e2: r4 =
                // wrapper; 0x1ee1e4/e6: readerRec null → init path.
                mcd::ALArchiveReaderRec* rec = wrapper
                    ? static_cast<mcd::ALArchiveReaderRec*>(wrapper->readerRec)
                    : nullptr;
                if (rec == nullptr) {
                    // 0x1ee30a-30e: wrapper->vtbl[0](wrapper) [r0 = wrapper];
                    // 0x1ee310: r6 = wrapper->readerRec re-read.
                    if (wrapper)
                        gfx::VFuncO<void (*)(mcd::ALArchiveWrapper*)>(
                            wrapper->vtable, 0x0 / 4)(wrapper);
                    rec = wrapper
                        ? static_cast<mcd::ALArchiveReaderRec*>(wrapper->readerRec)
                        : nullptr;
                }

                // ── progress check (0x1ee1ea) ────────────────────────────────
                // 0x1ee1ea: r0 = readerRec->reader (+4); 0x1ee1ec: r1 = 0;
                // 0x1ee1ee/f0/f2: r0 = reader->vtbl[0x38](reader, 0).
                mcd::ALArchiveReader* reader =
                    rec ? static_cast<mcd::ALArchiveReader*>(rec->reader)
                        : nullptr;
                uint32_t progress = 0;
                if (reader)
                    progress =
                        gfx::VFuncO<uint32_t (*)(mcd::ALArchiveReader*, uint32_t)>(
                            reader->vtable, 0x38 / 4)(reader, 0);
                // 0x1ee1f4/f8: the bitwise gate (progress & 0xff000000) ==
                // 0x40000000; 0x1ee1fe: mov.eq r4, #0 (texIdx = 0); 0x1ee200:
                // bne → park + next name.
                if ((progress & 0xff000000u) == 0x40000000u) {
                    uint32_t texIdx = 0;
                    // ── texture loop (0x1ee230) ─────────────────────────────
                    for (;;) {
                        // 0x1ee230-236: r0 = reader->vtbl[0x40](reader) = count;
                        // 0x1ee238: cmp r4, r0; 0x1ee23c: bcs → done (texIdx >=
                        // count, unsigned).
                        uint32_t count = reader
                            ? gfx::VFuncO<uint32_t (*)(mcd::ALArchiveReader*)>(
                                  reader->vtable, 0x40 / 4)(reader)
                            : 0;
                        if (texIdx >= count) break;
                        // 0x1ee23a: r1 = r4 (texIdx); 0x1ee23e-244:
                        // r0 = reader->vtbl[0x38](reader, texIdx) = raw texID;
                        // 0x1ee246: bic r0, r0, #0xff000000 (TOP BYTE CLEARED);
                        // 0x1ee24a: r0 = ALTextureImp::CreateTry(texID).
                        const uint32_t rawID =
                            gfx::VFuncO<uint32_t (*)(mcd::ALArchiveReader*,
                                                     uint32_t)>(
                                reader->vtable, 0x38 / 4)(reader, texIdx);
                        const uint32_t texID = rawID & 0x00ffffffu;
                        gfx::al::TexResult* texW =
                            mcd::s_alTextureCreateTry
                                ? mcd::s_alTextureCreateTry(texID)
                                : nullptr;
                        // 0x1ee24e: r3 = texWrapper->tex (+0x40); 0x1ee250:
                        // r9 = texWrapper; 0x1ee252-256: tex null → init path.
                        gfx::al::ALTexture* tex =
                            texW ? texW->texture : nullptr;
                        if (tex == nullptr) {
                            // 0x1ee204-208: texWrapper->vtbl[0](texWrapper)
                            // [r0 = r9]; 0x1ee20a: tex re-read.
                            if (texW)
                                gfx::VFuncO<void (*)(gfx::al::TexResult*)>(
                                    texW->vtable, 0x0 / 4)(texW);
                            tex = texW ? texW->texture : nullptr;
                        }
                        // 0x1ee20a: r3 = texW->tex re-read (r9 = texW);
                        // 0x1ee20e: r0 = tex->imp (+4) — the +0x70 RECEIVER
                        // (raw-bytes verified with capstone); 0x1ee210: r1 = 1;
                        // 0x1ee212: local_tex (sp+0) = tex; 0x1ee214/16/18:
                        // imp->vtbl[0x70](imp, 1).
                        void* local_tex = tex;
                        if (tex && tex->imp)
                            gfx::VFuncO<void (*)(gfx::al::ALTextureImp*,
                                                 uint32_t)>(
                                tex->imp->vtable, 0x70 / 4)(tex->imp, 1);
                        // 0x1ee21a: r3 = end; 0x1ee21c: r2 = capacity;
                        // 0x1ee21e/20: end == capacity → emplace path.
                        if (mcd::p_mapTexList) {
                            void** end =
                                static_cast<void**>(mcd::p_mapTexList->end);
                            void** cap =
                                static_cast<void**>(mcd::p_mapTexList->cap);
                            if (end == cap) {
                                // 0x1ee300-304: r0 = 0x6d8b30 (&MapTexList),
                                // r1 = sp (&local_tex); bl _M_emplace_back_aux.
                                if (mcd::s_emplaceBack)
                                    mcd::s_emplaceBack(mcd::p_mapTexList,
                                                       &local_tex);
                            } else {
                                // 0x1ee222/24/26: *end = tex iff end != null;
                                // 0x1ee228/2a/22c: end = end + one element
                                // (the original's +4 32-bit advance).
                                if (end != nullptr) *end = local_tex;
                                mcd::p_mapTexList->end =
                                    reinterpret_cast<void*>(end + 1);
                            }
                        }
                        // 0x1ee22e: texIdx++.
                        ++texIdx;
                    }
                    // 0x1ee258-25e: readerRec->vtbl[0x8](readerRec, texIdx)
                    // [r0 = r6 = rec; r1 = r4 = texIdx == count].
                    if (rec)
                        gfx::VFuncO<void (*)(mcd::ALArchiveReaderRec*,
                                             uint32_t)>(rec->vtable,
                                                        0x8 / 4)(rec, texIdx);
                    // 0x1ee260: r0 = *(r8+4); r8 += 4; 0x1ee264/266: next name
                    // non-null → process_archive; null → fall into the tail.
                    ++it;
                    name = *it;
                    if (name) continue;
                    break;
                } else {
                    // 0x1ee1d2: MapAar (0x6d8b2c) = r6 (the parked readerRec);
                    // 0x1ee1d4: r0 = *(r8+4); r8 += 4; 0x1ee1d8/da: null →
                    // tail, else process the next archive.
                    if (mcd::p_mapAar) *mcd::p_mapAar = rec;
                    ++it;
                    name = *it;
                    if (name) continue;
                    break;
                }
            }
        }
    }

    // ── Step 3: the tail (0x1ee268) — ALWAYS runs ───────────────────────────
    // 0x1ee268: trEvDeleteEventTable(); 0x1ee26c: trStDeleteMainStationTable();
    // 0x1ee270: freeTaikouList().
    if (mcd::s_trEvDeleteEventTable) mcd::s_trEvDeleteEventTable();
    if (mcd::s_trStDeleteMainStationTable)
        mcd::s_trStDeleteMainStationTable();
    if (mcd::s_freeTaikouList) mcd::s_freeTaikouList();

    // ── Step 4: the fresh map buffer (0x1ee274-2a6) ─────────────────────────
    // 0x1ee274: r0 = GetStageMapDatFile(); 0x1ee278: r0 = CdGetFileSize(r0);
    // 0x1ee27c-28a: r0 = Xcalloc(size, "8 MAPDAT", 0)  [0x42c54c, verified].
    const int32_t mapFile =
        mcd::s_getStageMapDatFile ? mcd::s_getStageMapDatFile() : 0;
    const uint32_t mapSize =
        mcd::s_cdGetFileSize ? mcd::s_cdGetFileSize(mapFile) : 0;
    void* mapBuf = mcd::s_xcalloc ? mcd::s_xcalloc(mapSize, "8 MAPDAT", 0)
                                  : nullptr;
    // 0x1ee28e: r7 = ReadMapData_Next (0x6d8b14); 0x1ee290: r6 = r0 (mapBuf);
    // 0x1ee292: ReadMapData (0x6d8b08) = mapBuf.
    void* mapNext = mcd::p_readMapDataNext ? *mcd::p_readMapDataNext : nullptr;
    if (mcd::p_readMapData) *mcd::p_readMapData = mapBuf;
    // 0x1ee298/9c: GetStageMapDatFile() + CdGetFileSize() RE-FETCHED (the
    // memcpy size is not the Xcalloc size); 0x1ee2a0-2a6:
    // memcpy(mapBuf, ReadMapData_Next, size).
    const int32_t mapFile2 =
        mcd::s_getStageMapDatFile ? mcd::s_getStageMapDatFile() : 0;
    const uint32_t mapSize2 =
        mcd::s_cdGetFileSize ? mcd::s_cdGetFileSize(mapFile2) : 0;
    if (mcd::s_memCpy) mcd::s_memCpy(mapBuf, mapNext, mapSize2);

    // ── Step 5: the fresh anim buffer (0x1ee2aa-2d8) — iff the anim file ────
    // exists (0x1ee2ae/2b2: `adds r3, r0, #1; beq` → animFile == 0xffffffff
    // skips the whole block).
    const int32_t animFile =
        mcd::s_getStageAnimDatFile ? mcd::s_getStageAnimDatFile() : 0;
    if (static_cast<uint32_t>(animFile) != 0xffffffffu) {
        // 0x1ee2b4: r0 = CdGetFileSize(animFile); 0x1ee2b8-2c2:
        // r0 = Xcalloc(size, "8 ANIMDAT", 0)  [0x42c558, verified].
        const uint32_t animSize =
            mcd::s_cdGetFileSize ? mcd::s_cdGetFileSize(animFile) : 0;
        void* animBuf =
            mcd::s_xcalloc ? mcd::s_xcalloc(animSize, "8 ANIMDAT", 0) : nullptr;
        // 0x1ee2c6: r7 = animBuf; 0x1ee2c8: r0 = r6 (animFile held — NO second
        // GetStageAnimDatFile); 0x1ee2ca: r6 = ReadAnimData_Next (0x6d8b10);
        // 0x1ee2cc: ReadAnimData (0x6d8b0c) = animBuf.
        void* animNext =
            mcd::p_readAnimDataNext ? *mcd::p_readAnimDataNext : nullptr;
        if (mcd::p_readAnimData) *mcd::p_readAnimData = animBuf;
        // 0x1ee2ce: r0 = CdGetFileSize(animFile) RE-FETCHED; 0x1ee2d2-2d8:
        // memcpy(animBuf, ReadAnimData_Next, size).
        const uint32_t animSize2 =
            mcd::s_cdGetFileSize ? mcd::s_cdGetFileSize(animFile) : 0;
        if (mcd::s_memCpy) mcd::s_memCpy(animBuf, animNext, animSize2);
    }

    // ── Step 6: point the *P slots at the _Next words, free them, clear the ─
    // ── IDs, setMapData (0x1ee2dc-2f6) ──────────────────────────────────────
    // 0x1ee2dc: r3 = 0x6d8b14 (&ReadMapData_Next); 0x1ee2de: r2 = r3 - 4
    // (0x6d8b10 = &ReadAnimData_Next); 0x1ee2e2: ReadMapDataP (0x6d8b1c) =
    // &ReadMapData_Next; 0x1ee2e4: ReadAnimDataP (0x6d8b18) = &ReadAnimData_Next.
    if (mcd::p_readMapDataP) *mcd::p_readMapDataP = mcd::p_readMapDataNext;
    if (mcd::p_readAnimDataP) *mcd::p_readAnimDataP = mcd::p_readAnimDataNext;
    // 0x1ee2e6: XfreeN(&ReadMapData_Next) [DIRECT, r0 = 0x6d8b14];
    // 0x1ee2ea/2ec: r0 = ReadAnimDataP (reloaded from the slot),
    // XfreeN(ReadAnimDataP) [VIA THE SLOT].
    if (mcd::s_xfreeN) mcd::s_xfreeN(mcd::p_readMapDataNext);
    if (mcd::s_xfreeN && mcd::p_readAnimDataP)
        mcd::s_xfreeN(reinterpret_cast<void**>(*mcd::p_readAnimDataP));
    // 0x1ee2f0-2f4: MapDataID (0x6d8b20) = 0; AnimDataID (0x6d8b24) = 0.
    if (mcd::p_mapDataID) *mcd::p_mapDataID = 0;
    if (mcd::p_animDataID) *mcd::p_animDataID = 0;
    // 0x1ee2f6: setMapData() — the final call.
    if (mcd::s_setMapData) mcd::s_setMapData();
}

}  // namespace dgf
