// src/graphics/map_read.h — the byte-exact port of Map_Read (0x1edf9d), the
// map/anim DATA loader. It compares getReadStageDataAddr() to the CurrentStage
// global and runs one of four paths:
//
//   * same stage (addrs equal), param_1 != 0 : the FAST path — skip all
//     teardown/loading, point the P slots at the NEXT handle pair, the
//     cdBuffLoadFile code* slot at 0x1ad091, and load the map/anim files.
//   * same stage, param_1 == 0 : the FINAL path — P slots at the CURRENT
//     handle pair, cdBuffLoadFile slot at 0x1acf91, then load.
//   * stage change, param_1 != 0 : the FAST path (identical to the first,
//     reached through a different entry).
//   * stage change, param_1 == 0 : the STAGE-CHANGE path — record the new
//     stage, close the MapAar archive through its vtable, release every
//     MapTexList texture LAST → FIRST, collapse the list, then walk the new
//     stage's archive-name list (at stage+0x4c): per name, CreateTry the
//     archive, open it when its inner pointer (+0x30) is null, poll
//     reader->vtbl+0x38(reader, 0) until the bitwise readiness gate
//     (progress & 0xff000000) == 0x40000000, load every texture
//     (reader->vtbl+0x40 count, per-idx id from reader->vtbl+0x38(idx)
//     & 0x00ffffff), close the archive, advance to the next name. On the way
//     past a NOT-READY archive the leftover inner pointer is stored into the
//     MapAar global (the "stale store" the decompiler buries — see trap 2).
//     The path then falls into the FINAL slot setup and the shared load
//     section.
//
// The shared LOAD section (all paths converge at 0x1ee052):
//     readCheck = 0;  (done just before the slot setup on every path)
//     <slot setup: cdBuffLoadFile, ReadMapDataP, ReadAnimDataP>
//     sprintf(strr, "8 MAPDAT_%d", param_1);
//     *ReadMapDataP = (*cdBuffLoadFile)(GetStageMapDatFile(), 0x1ed9a9, strr);
//     MapDataID = CdGetQueueID();  readCheck++;
//     if (GetStageAnimDatFile() != -1) {
//       sprintf(strr, "8 animdat_%d", param_1);
//       *ReadAnimDataP = (*cdBuffLoadFile)(animFile, 0x1ed9a9, strr);
//       AnimDataID = CdGetQueueID();  readCheck++;
//     }
//     CheckSpecialModel();
//
// Source of truth: Ghidra program `dgf` — Map_Read @ 0x1edf9d (Thumb; the
// disassembly lists the entry at 0x1edf9c, 192 instructions, body to
// 0x1ee186, literal pool 0x1ee188-0x1ee194). Raw disassembly (GROUND TRUTH)
// verified instruction-by-instruction:
//
//   001edf9c: push {r4,r5,r6,r7,r8,r9,r10,lr}
//   001edfa0: movw r4, #0x8b00    ┐
//   001edfa4: sub  sp, #0x8       │ 8-byte local area (the pushed texture ptr)
//   001edfa6: movt r4, #0x6d      ┘ r4 = 0x6d8b00 (struct base)
//   001edfaa: mov  r9, r0            r9 = param_1
//   001edfac: bl   0x001a0e4c        r0 = getReadStageDataAddr()   [DIRECT]
//   001edfb0: ldr  r3, [r4,#0x28]    r3 = CurrentStage (0x6d8b28)
//   001edfb2: mov  r7, r0            r7 = stage
//   001edfb4: cmp  r0, r3
//   001edfb6: beq.w 0x001ee17a       stage == CurrentStage → L_same
//   001edfba: cmp.w r9, #0x0         STAGE CHANGE: param_1 != 0?
//   001edfbe: bne  0x001ee03c          → L_fast
//   ── STAGE CHANGE, param_1 == 0 ──────────────────────────────────────────
//   001edfc0: ldr  r0, [r4,#0x2c]    r0 = MapAar (0x6d8b2c)
//   001edfc2: str  r7, [r4,#0x28]    CurrentStage = stage
//   001edfc4: cbz  r0, 0x001edfcc    if MapAar == 0 skip the close
//   001edfc6: ldr  r3, [r0,#0x0]     vtable
//   001edfc8: ldr  r3, [r3,#0x8]     vtbl+0x8 (the 3rd word)
//   001edfca: blx  r3                MapAar->vtbl+8(MapAar)  [vtable close]
//   001edfcc: ldr  r3, [r4,#0x30]    r3 = MapTexList.start
//   001edfce: ldr  r6, [r4,#0x34]    r6 = MapTexList.end
//   001edfd0: subs r6, r6, r3
//   001edfd2: asrs r6, r6, #0x2      r6 = count
//   001edfd4: subs r5, r6, #0x1      r5 = count - 1
//   001edfd6: bmi  0x001edff0        count == 0 → skip the release loop
//   001edfd8: add.w r6, r6, #0x40000000 ┐
//   001edfdc: subs r6, #0x1             │ the 0x40000000 bias idiom:
//   001edfde: lsls r6, r6, #0x2         ┘ r6 = (count-1)*4 (last elem offset)
// L_rel:
//   001edfe0: ldr  r0, [r3,r6]      r0 = elem = start[count-1-i]  [LAST first]
//   001edfe2: subs r6, #0x4
//   001edfe4: ldr  r3, [r0,#0x0]     vtable
//   001edfe6: ldr  r3, [r3,#0x8]     vtbl+0x8
//   001edfe8: blx  r3                elem->vtbl+8(elem)  [vtable release]
//   001edfea: subs r5, #0x1
//   001edfec: ldr  r3, [r4,#0x30]    r3 = start (reloaded each pass)
//   001edfee: bpl  L_rel
//   001edff0: ldr  r2, [r7,#0x4c]    r2 = *(stage+0x4c) = archive-name list
//   001edff2: str  r3, [r4,#0x34]    MapTexList.end = start  [collapse]
//   001edff4: ldr  r0, [r2,#0x0]     r0 = names[0] (first archive name)
//   001edff6: cmp  r0, #0x0
//   001edff8: beq.w 0x001ee14e       null → L_final_entry
//   001edffc: movw r7, #0x8b00    ┐
//   001ee000: mov  r8, r2         │ r8 = name-list cursor; r7 = base
//   001ee002: movt r7, #0x6d      ┘
//   001ee006: b  0x001ee014         (first CreateTry: NO MapAar store)
// L_adv:
//   001ee008: str  r6, [r4,#0x2c]  MapAar = r6 — the PREVIOUS archive's inner
//                                   pointer (leftover register; trap 2)
//   001ee00a: ldr.w r0, [r8,#0x4]!  r0 = next name; r8 += 4
//   001ee00e: cmp  r0, #0x0
//   001ee010: beq.w 0x001ee14e       null → L_final_entry
// L_try:
//   001ee014: bl   0x002d51b0        r0 = ALArchiveImp::CreateTry(name) [DIRECT]
//   001ee018: ldr  r6, [r0,#0x30]    r6 = inner = wrapper->+0x30
//   001ee01a: mov  r5, r0            r5 = wrapper
//   001ee01c: cmp  r6, #0x0
//   001ee01e: beq.w 0x001ee170       inner == 0 → L_open
//   001ee022: ldr  r0, [r6,#0x4]     r0 = reader = inner->+0x4
//   001ee024: movs r1, #0x0
//   001ee026: ldr  r3, [r0,#0x0]     vtable
//   001ee028: ldr  r3, [r3,#0x38]    vtbl+0x38 (the 15th word)
//   001ee02a: blx  r3                progress = reader->vtbl+38(reader, 0)
//   001ee02c: and  r0, r0, #0xff000000
//   001ee030: cmp.w r0, #0x40000000  THE BITWISE GATE — not FP math
//   001ee034: it   eq
//   001ee036: mov.eq r5, #0x0         idx = 0
//   001ee038: bne  L_adv               not ready → store+advance (L_adv)
//   001ee03a: b  0x001ee114            ready → L_texcnt
// L_fast:
//   001ee03c: movs r3, #0x0
//   001ee03e: str  r3, [r4,#0x0]     readCheck (0x6d8b00) = 0
//   001ee040: ldr  r2, [0x001ee188]  r2 = 0x6d8b14 = &ReadMapData_Next (pool)
//   001ee042: movw r3, #0xd091    ┐
//   001ee046: movt r3, #0x1a      │ r3 = 0x1ad091 (FAST cd variant)
//   001ee04a: str  r3, [r4,#0x3c]   cdBuffLoadFile (0x6d8b3c) = 0x1ad091
//   001ee04c: subs r3, r2, #0x4     r3 = 0x6d8b10 = &ReadAnimData_Next
//   001ee04e: str  r2, [r4,#0x1c]   ReadMapDataP (0x6d8b1c) = &ReadMapData_Next
//   001ee050: str  r3, [r4,#0x18]   ReadAnimDataP (0x6d8b18) = &ReadAnimData_Next
// L_load:
//   001ee052: movw r0, #0x25b0
//   001ee056: movw r1, #0xc530
//   001ee05a: movt r1, #0x42        r1 = 0x42c530 = "8 MAPDAT_%d" (verified)
//   001ee05e: mov  r2, r9            r2 = param_1
//   001ee060: movt r0, #0x6f        r0 = 0x6f25b0 = strr (the buffer)
//   001ee064: movw r5, #0x8b00
//   001ee068: blx  0x0017c244        sprintf(strr, "8 MAPDAT_%d", param_1)
//   001ee06c: ldr  r6, [r4,#0x1c]    r6 = ReadMapDataP (the slot VALUE)
//   001ee06e: movt r5, #0x6d        r5 = base
//   001ee072: ldr  r7, [r4,#0x3c]    r7 = cdBuffLoadFile (the slot VALUE)
//   001ee074: bl   0x001a0f68        r0 = GetStageMapDatFile()   [DIRECT]
//   001ee078: movw r1, #0xd9a9    ┐
//   001ee07c: movw r2, #0x25b0    │
//   001ee080: movt r1, #0x1e      │ r1 = 0x1ed9a9 (callback constant);
//   001ee084: movt r2, #0x6f      ┘ r2 = strr
//   001ee088: blx  r7               r0 = (*cdBuffLoadFile)(mapFile,0x1ed9a9,strr)
//   001ee08a: str  r0, [r6,#0x0]    *ReadMapDataP = r0
//   001ee08c: bl   0x001aca88        r0 = CdGetQueueID()           [DIRECT]
//   001ee090: ldr  r3, [r4,#0x0]    r3 = readCheck
//   001ee092: str  r0, [r4,#0x20]    MapDataID (0x6d8b20) = r0
//   001ee094: adds r3, #0x1
//   001ee096: str  r3, [r4,#0x0]     readCheck = r3 + 1
//   001ee098: bl   0x001a0f88        r0 = GetStageAnimDatFile()    [DIRECT]
//   001ee09c: adds r3, r0, #0x1
//   001ee09e: mov  r4, r0            r4 = animFile
//   001ee0a0: beq  0x001ee0de        animFile == -1 → L_chk (skip anim load)
//   001ee0a2: movw r0, #0x25b0
//   001ee0a6: movw r1, #0xc53c
//   001ee0aa: mov  r2, r9
//   001ee0ac: movt r1, #0x42        r1 = 0x42c53c = "8 animdat_%d" (verified)
//   001ee0b0: movt r0, #0x6f
//   001ee0b4: blx  0x0017c244        sprintf(strr, "8 animdat_%d", param_1)
//   001ee0b8: ldr  r6, [r5,#0x18]    r6 = ReadAnimDataP
//   001ee0ba: movw r1, #0xd9a9    ┐
//   001ee0be: movw r2, #0x25b0    │
//   001ee0c2: ldr  r3, [r5,#0x3c]   r3 = cdBuffLoadFile (reloaded)
//   001ee0c4: movt r1, #0x1e      │ r1 = 0x1ed9a9; r2 = strr
//   001ee0c8: movt r2, #0x6f      ┘
//   001ee0cc: mov  r0, r4            r0 = animFile
//   001ee0ce: blx  r3               r0 = (*cdBuffLoadFile)(animFile,0x1ed9a9,strr)
//   001ee0d0: str  r0, [r6,#0x0]     *ReadAnimDataP = r0
//   001ee0d2: bl   0x001aca88        r0 = CdGetQueueID()
//   001ee0d6: ldr  r3, [r5,#0x0]     r3 = readCheck
//   001ee0d8: str  r0, [r5,#0x24]    AnimDataID (0x6d8b24) = r0
//   001ee0da: adds r3, #0x1
//   001ee0dc: str  r3, [r5,#0x0]     readCheck = r3 + 1
// L_chk:
//   001ee0de: bl   0x001ef278        CheckSpecialModel()          [DIRECT]
//   001ee0e2: add  sp, #0x8
//   001ee0e4: pop.w {r4,r5,r6,r7,r8,r9,r10,pc}
// L_texopen:
//   001ee0e8: ldr  r3, [r0,#0x0]     vtable (r0 = texWrapper)
//   001ee0ea: ldr  r3, [r3,#0x0]     vtbl+0x0
//   001ee0ec: blx  r3                texWrapper->vtbl+0(texWrapper)  [open]
//   001ee0ee: ldr.w r3, [r10,#0x40]  r3 = tex = texWrapper->+0x40 (reload)
// L_texuse:
//   001ee0f2: ldr  r0, [r3,#0x4]     r0 = p = [tex+4]  (NOT the wrapper)
//   001ee0f4: movs r1, #0x1
//   001ee0f6: str  r3, [sp,#0x0]     local = tex (the stack vector element)
//   001ee0f8: ldr  r3, [r0,#0x0]     vtable
//   001ee0fa: ldr  r3, [r3,#0x70]    vtbl+0x70 (the 29th word)
//   001ee0fc: blx  r3                p->vtbl+70(p, 1)
//   001ee0fe: ldr  r3, [r4,#0x34]    r3 = MapTexList.end
//   001ee100: ldr  r2, [r4,#0x38]    r2 = MapTexList.capacity
//   001ee102: cmp  r3, r2
//   001ee104: beq  0x001ee166        end == capacity → L_empl
//   001ee106: ldr  r2, [sp,#0x0]     r2 = tex (from the stack local)
//   001ee108: cbz  r3, 0x001ee10e    end == 0 → skip the element store
//   001ee10a: str  r2, [r3,#0x0]     *end = tex
//   001ee10c: ldr  r3, [r7,#0x34]    r3 = end (reloaded)
//   001ee10e: adds r3, #0x4
//   001ee110: str  r3, [r4,#0x34]    end = end + 4 (one 32-bit element)
//   001ee112: adds r5, #0x1           idx++
// L_texcnt:
//   001ee114: ldr  r0, [r6,#0x4]     r0 = reader (reloaded each pass)
//   001ee116: ldr  r3, [r0,#0x0]     vtable
//   001ee118: ldr  r3, [r3,#0x40]    vtbl+0x40 (the 17th word)
//   001ee11a: blx  r3                count = reader->vtbl+40(reader)
//   001ee11c: cmp  r5, r0             idx >= count?
//   001ee11e: mov  r1, r5             r1 = idx (for the id call)
//   001ee120: bcs  0x001ee13c        yes → L_close
//   001ee122: ldr  r0, [r6,#0x4]
//   001ee124: ldr  r3, [r0,#0x0]
//   001ee126: ldr  r3, [r3,#0x38]
//   001ee128: blx  r3                pr = reader->vtbl+38(reader, idx)
//   001ee12a: bic  r0, r0, #0xff000000  id = pr & 0x00ffffff
//   001ee12e: bl   0x0029a130        r0 = ALTextureImp::CreateTry(id) [DIRECT]
//   001ee132: ldr  r3, [r0,#0x40]    r3 = tex = texWrapper->+0x40
//   001ee134: mov  r10, r0           r10 = texWrapper
//   001ee136: cmp  r3, #0x0
//   001ee138: bne  0x001ee0f2        tex != 0 → L_texuse
//   001ee13a: b  0x001ee0e8          tex == 0 → L_texopen
// L_close:
//   001ee13c: ldr  r3, [r6,#0x0]     vtable (r6 = inner)
//   001ee13e: mov  r0, r6            r0 = inner
//   001ee140: ldr  r3, [r3,#0x8]     vtbl+0x8
//   001ee142: blx  r3                inner->vtbl+8(inner)  [archive close]
//   001ee144: ldr.w r0, [r8,#0x4]!   r0 = next name; r8 += 4
//   001ee148: cmp  r0, #0x0
//   001ee14a: bne.w L_try            non-null → next archive
// L_final_entry:
//   001ee14e: movs r3, #0x0
//   001ee150: str  r3, [r4,#0x0]     readCheck = 0
// L_final:
//   001ee152: ldr  r2, [0x001ee18c]  r2 = 0x6d8b08 = &ReadMapData (pool)
//   001ee154: movw r3, #0xcf91    ┐
//   001ee158: movt r3, #0x1a      │ r3 = 0x1acf91 (FINAL cd variant)
//   001ee15c: str  r3, [r4,#0x3c]   cdBuffLoadFile = 0x1acf91
//   001ee15e: adds r3, r2, #0x4     r3 = 0x6d8b0c = &ReadAnimData
//   001ee160: str  r2, [r4,#0x1c]   ReadMapDataP = &ReadMapData
//   001ee162: str  r3, [r4,#0x18]   ReadAnimDataP = &ReadAnimData
//   001ee164: b  L_load
// L_empl:
//   001ee166: ldr  r0, [0x001ee190]  r0 = 0x6d8b30 = &MapTexList (pool)
//   001ee168: mov  r1, sp            r1 = &local
//   001ee16a: bl   0x001ee32c        std::vector::_M_emplace_back_aux(&vec,&local)
//   001ee16e: b  0x001ee112          idx++ → L_texcnt
// L_open:
//   001ee170: ldr  r3, [r0,#0x0]     vtable (r0 = wrapper)
//   001ee172: ldr  r3, [r3,#0x0]     vtbl+0x0
//   001ee174: blx  r3                wrapper->vtbl+0(wrapper)  [archive open]
//   001ee176: ldr  r6, [r5,#0x30]    r6 = inner (reloaded after the open)
//   001ee178: b  0x001ee022           → the progress poll
// L_same:
//   001ee17a: movs r3, #0x0
//   001ee17c: str  r3, [r4,#0x0]     readCheck = 0
//   001ee17e: cmp.w r9, #0x0
//   001ee182: bne.w 0x001ee040       param_1 != 0 → L_fast slot setup
//                                   (NOTE: 0x1ee040, i.e. AFTER the
//                                   readCheck=0 at 0x1ee03e — that store
//                                   already happened at 0x1ee17c)
//   001ee186: b  0x001ee152          else → L_final
//
// Literal pool (hexdumped, ground truth): 0x1ee188 = 0x006d8b14
// (&ReadMapData_Next); 0x1ee18c = 0x006d8b08 (&ReadMapData); 0x1ee190 =
// 0x006d8b30 (&MapTexList).
//
// Format strings (hexdumped at 0x42c530, do NOT trust the decompiler text):
//   0x42c530: 38 20 4d 41 50 44 41 54 5f 25 64 00  = "8 MAPDAT_%d"
//   0x42c53c: 38 20 61 6e 69 6d 64 61 74 5f 25 64 00 = "8 animdat_%d"
//   (both with the exact "8 " prefix)
//
// ── Decompiler traps (disasm above is the ground truth) ──────────────────────
//  1. The FAST and FINAL paths differ ONLY in the cdBuffLoadFile code pointer
//     (0x1ad091 vs 0x1acf91) and which handle pair the P slots point at
//     (Next vs current). The decompiler merges them into one label; the disasm
//     shows two distinct movw/movt constant sites (0x1ee042-4a and
//     0x1ee154-5c). The port keeps two distinct value seams (s_cdBuffLoadFile
//     Fast/Final) and writes the selected one into the 0x6d8b3c slot, exactly
//     as the original does.
//  2. The decompiler renders `MapAar = piVar12` inside the archive loop, but
//     the disasm places the store (0x1ee008) at the TOP of the advance path —
//     it stores r6, a LEFTOVER register holding the previous archive's inner
//     pointer (on the first advance that is the not-ready archive just
//     polled; the register is simply whatever the previous iteration left
//     there). The store happens BEFORE the next name is fetched (0x1ee00a),
//     and the very first CreateTry (reached via 0x1ee006) bypasses it
//     entirely. The port reproduces the store order exactly; it is NOT
//     "cleaned up" into a post-CreateTry assignment.
//  3. The P slots are set from literal-pool words (0x1ee188 → 0x6d8b14 for
//     ReadMapDataP/FAST, 0x1ee18c → 0x6d8b08 for ReadMapDataP/FINAL), the
//     companion anim addresses being ±4 arithmetic on them. Hexdumped above;
//     the port's slot stores use the bound mirror addresses per path.
//  4. The reverse release loop (0x1edfe0..0x1edfee) uses the 0x40000000 bias
//     idiom to walk byte offsets (count-1)*4 .. 0 over 4-byte elements. The
//     OBSERVABLE behaviour is: release start[count-1] first, down to
//     start[0]. The port reproduces the iteration order (last → first), not
//     the biased arithmetic.
//  5. The cdBuffLoadFile calls pass the literal 0x1ed9a9 (a callback/offset
//     constant) as the SECOND argument (r1) on both call sites (0x1ee088,
//     0x1ee0ce). The port passes it verbatim.
//  6. The progress gate is a BITWISE op: `and r0, r0, #0xff000000; cmp r0,
//     #0x40000000` — reproduced as (progress & 0xff000000u) == 0x40000000u,
//     NOT a float range test.
//  7. The decompiler DROPS the receiver arguments of the vtable close calls:
//     it prints `(**(code **)(*MapAar + 8))();` but the disasm keeps r0
//     (MapAar / elem / inner) alive across the blx — the calls are
//     obj->vtbl+8(obj) with the object as 'this'.
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   struct @ 0x6d8b00 (r4/r7 base), 16 words — field names shared with
//   map_cancel.h / map_free_2.h:
//     +0x00  0x6d8b00  readCheck           u32  — queued-load counter
//     +0x08  0x6d8b08  ReadMapData         ptr  — CURRENT map data handle
//     +0x0c  0x6d8b0c  ReadAnimData        ptr  — CURRENT anim data handle
//     +0x10  0x6d8b10  ReadAnimData_Next   ptr  — NEXT anim data handle
//     +0x14  0x6d8b14  ReadMapData_Next    ptr  — NEXT map data handle
//     +0x18  0x6d8b18  ReadAnimDataP       ptr  — → ReadAnimData or _Next
//     +0x1c  0x6d8b1c  ReadMapDataP        ptr  — → ReadMapData or _Next
//     +0x20  0x6d8b20  MapDataID           u32  — current map data file ID
//     +0x24  0x6d8b24  AnimDataID          u32  — current anim data file ID
//     +0x28  0x6d8b28  CurrentStage        ptr  — active stage data table
//                                               (dereferenced at +0x4c for
//                                               the archive-name list)
//     +0x2c  0x6d8b2c  MapAar              ptr  — map AAR object (vtbl+8 close)
//     +0x30  0x6d8b30  MapTexList.start    ptr  — first list element
//     +0x34  0x6d8b34  MapTexList.end      ptr  — one past the last element
//     +0x38  0x6d8b38  MapTexList.capacity ptr  — one past the allocated end
//     +0x3c  0x6d8b3c  cdBuffLoadFile      code* — 0x1acf91 (FINAL) or
//                                               0x1ad091 (FAST)
//   0x6f25b0  strr                        char[] — the sprintf destination
//                                               buffer (a process global)
//
// The data handles, MapAar, the MapTexList elements, the stage tables and the
// name strings are 32-bit pointers/addresses in the original; in the 64-bit
// host they are host pointers. The P slots hold 32-bit ADDRESSES (0x6d8b08/0c
// or 0x6d8b10/14) in the original; in the host they hold host pointers to the
// mirror handle words. The cdBuffLoadFile slot holds a code pointer in the
// original; in the host it holds the bound variant's function pointer (the
// two variants are two value seams — see trap 1). The archive-name list at
// stage+0x4c is a null-terminated array of (host) char* in the host.
//
// ── Callee shapes (from the call sites) ─────────────────────────────────────
//   getReadStageDataAddr() @ 0x1a0e4c          → stage table pointer
//   ALArchiveImp::CreateTry(name) @ 0x2d51b0   → archive wrapper; the inner
//                                                 archive is at wrapper+0x30
//   ALTextureImp::CreateTry(id) @ 0x29a130     → texture wrapper; the inner
//                                                 texture is at wrapper+0x40
//   reader->vtbl+38(reader, arg)               → progress word: the top byte
//     (the "getProgress" vtable call)          is the load state, the low 24
//                                                 bits are the texture id.
//                                                 arg = 0 for the readiness
//                                                 poll, the texture index for
//                                                 the id fetch.
//   reader->vtbl+40(reader)                    → texture count
//   wrapper->vtbl+0(wrapper)                   → archive open
//   texWrapper->vtbl+0(texWrapper)             → texture open
//   p->vtbl+70(p, 1)  where p = [tex+4]        → the decompiler got this
//                                                 receiver right; it is NOT
//                                                 the wrapper
//   MapAar/elem/inner ->vtbl+8(obj)            → close/release ('this' = obj)
//   std::vector::_M_emplace_back_aux @ 0x1ee32c(vec, &elem)
//   sprintf @ 0x17c244(strr, fmt, param_1)
//   (*cdBuffLoadFile)(file, 0x1ed9a9, strr)    → the data handle
//   GetStageMapDatFile() @ 0x1a0f68            → u32 file id
//   GetStageAnimDatFile() @ 0x1a0f88           → i32 file id, -1 = absent
//   CdGetQueueID() @ 0x1aca88                  → u32 queue id
//   CheckSpecialModel() @ 0x1ef278
//
// ── Porting conventions (matching map_cancel.h / map_free_2.h) ──────────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR (control
//    flow + the exact sequence of operations and their arguments).
//  * Every sub-call is a SEAM — a bindable function pointer. An unbound seam
//    is null-guarded (skipped); the dependent store of an unbound cd call's
//    result is skipped too (the original always calls; the bindings are the
//    port's wiring).
//  * Every touched process-global word is a SEAM: a bindable slot pointer the
//    host binds to the real mirror and the test binds to a fixture word.
//  * The object-field reads (wrapper+0x30, inner+0x4, texWrapper+0x40,
//    tex+0x4, stage+0x4c) are raw host-pointer offsets, exactly as the
//    original's `ldr rX, [rY, #off]` sites.
//
// ── UNBOUND in the host (not wired yet) ──────────────────────────────────────
// The stub dgf::Map_Read(int) in native_ports.h is replaced by a forwarder to
// impl_Map_Read(param_1) at integration; the seams are bound there (the real
// native_ports.h targets and the session mirrors for the globals). Until then
// the byte-exact test (tests/map_read_test.cpp) is the only consumer; it
// supplies recording fixtures for every seam.

#pragma once

#include <cstddef>
#include <cstdint>
#include "ptr_width.h"

namespace dgf {

namespace mapread_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
// getReadStageDataAddr() @ 0x1a0e4c — returns the active stage data table
// (compared to CurrentStage; dereferenced at +0x4c for the archive-name list).
using GetReadStageDataAddrFn = void* (*)();
inline GetReadStageDataAddrFn s_getReadStageDataAddr = nullptr;  // 0x1a0e4c
inline void bindGetReadStageDataAddr(GetReadStageDataAddrFn f) {
    s_getReadStageDataAddr = f;
}

// MapAar->vtbl+8(MapAar) @ 0x1edfc6/c8/ca — the map archive close, the first
// operation of the stage-change teardown (the receiver survives the blx in
// r0 — the decompiler drops it).
using MapAarCloseFn = void (*)(void* obj);
inline MapAarCloseFn s_mapAarClose = nullptr;  // 0x1edfca
inline void bindMapAarClose(MapAarCloseFn f) { s_mapAarClose = f; }

// elem->vtbl+8(elem) @ 0x1edfe4/e6/e8 — the MapTexList element release in the
// reverse-order (LAST → FIRST) loop.
using TexReleaseFn = void (*)(void* obj);
inline TexReleaseFn s_texRelease = nullptr;  // 0x1edfe8
inline void bindTexRelease(TexReleaseFn f) { s_texRelease = f; }
// inner->vtbl+8(inner) @ 0x1ee13c/3e/140/142 — the archive close at the end
// of a texture loop (the receiver is the INNER archive in r0/r6).
using ArchiveCloseFn = void (*)(void* obj);
inline ArchiveCloseFn s_archiveClose = nullptr;  // 0x1ee142
inline void bindArchiveClose(ArchiveCloseFn f) { s_archiveClose = f; }


// ALArchiveImp::CreateTry(const char* name) @ 0x2d51b0 — returns the archive
// wrapper (the inner archive lives at wrapper+0x30).
using ALArchiveCreateTryFn = void* (*)(const char* name);
inline ALArchiveCreateTryFn s_alArchiveCreateTry = nullptr;  // 0x2d51b0
inline void bindALArchiveCreateTry(ALArchiveCreateTryFn f) {
    s_alArchiveCreateTry = f;
}

// wrapper->vtbl+0(wrapper) @ 0x1ee170/72/74 — the archive open, taken when
// wrapper+0x30 == 0 (the inner is then reloaded at 0x1ee176).
using ArchiveOpenFn = void (*)(void* wrapper);
inline ArchiveOpenFn s_archiveOpen = nullptr;  // 0x1ee174
inline void bindArchiveOpen(ArchiveOpenFn f) { s_archiveOpen = f; }

// reader->vtbl+38(reader, arg) @ 0x1ee026/28/2a (the readiness poll, arg 0)
// and 0x1ee122/24/26/28 (the per-texture id fetch, arg = the texture index).
// Returns the progress word; the top byte is the state, the low 24 bits the
// texture id (the port applies the exact and/bic masks at the call sites).
using ReaderGetProgressFn = uint32_t (*)(void* reader, uint32_t arg);
inline ReaderGetProgressFn s_readerGetProgress = nullptr;  // vtbl+0x38
inline void bindReaderGetProgress(ReaderGetProgressFn f) {
    s_readerGetProgress = f;
}

// reader->vtbl+40(reader) @ 0x1ee114/16/18/1a — the texture count, fetched at
// EVERY texture-loop iteration (before the idx >= count compare).
using ReaderTexCountFn = uint32_t (*)(void* reader);
inline ReaderTexCountFn s_readerTexCount = nullptr;  // vtbl+0x40
inline void bindReaderTexCount(ReaderTexCountFn f) { s_readerTexCount = f; }

// ALTextureImp::CreateTry(uint32_t id) @ 0x29a130 — returns the texture
// wrapper (the inner texture lives at wrapper+0x40).
using ALTextureCreateTryFn = void* (*)(uint32_t id);
inline ALTextureCreateTryFn s_alTextureCreateTry = nullptr;  // 0x29a130
inline void bindALTextureCreateTry(ALTextureCreateTryFn f) {
    s_alTextureCreateTry = f;
}

// texWrapper->vtbl+0(texWrapper) @ 0x1ee0e8/ea/ec — the texture open, taken
// when texWrapper+0x40 == 0 (the inner is then reloaded at 0x1ee0ee).
using TexWrapperOpenFn = void (*)(void* wrapper);
inline TexWrapperOpenFn s_texWrapperOpen = nullptr;  // 0x1ee0ec
inline void bindTexWrapperOpen(TexWrapperOpenFn f) { s_texWrapperOpen = f; }

// p->vtbl+70(p, 1) @ 0x1ee0f8/fa/fc, where p = [tex+4] — the receiver is the
// object at tex+0x4, NOT the wrapper (the decompiler got this one right).
using TexInner0x70Fn = void (*)(void* p, uint32_t arg);
inline TexInner0x70Fn s_texInner0x70 = nullptr;  // 0x1ee0fc
inline void bindTexInner0x70(TexInner0x70Fn f) { s_texInner0x70 = f; }

// std::vector::_M_emplace_back_aux(vector, &elem) @ 0x1ee32c — taken when
// MapTexList.end == capacity; the vector grows its own end (the port does not
// also bump end on this path — 0x1ee16e jumps straight to the idx++).
using EmplaceBackAuxFn = void (*)(void* vec, const void* elem);
inline EmplaceBackAuxFn s_emplaceBackAux = nullptr;  // 0x1ee32c
inline void bindEmplaceBackAux(EmplaceBackAuxFn f) { s_emplaceBackAux = f; }

// sprintf @ 0x17c244 — called as (strr, fmt, param_1); the original is
// variadic, the seam is the exact 3-arg shape this function uses (the host
// binds a thin forwarder to the real sprintf).
using SprintfFn = int (*)(char* dst, const char* fmt, int32_t arg);
inline SprintfFn s_sprintf = nullptr;  // 0x17c244
inline void bindSprintf(SprintfFn f) { s_sprintf = f; }

// The cdBuffLoadFile code* slot (0x6d8b3c) is written per path and CALLED
// THROUGH on the load section: (*slot)(file, 0x1ed9a9, strr) → the data
// handle. The two native variants (trap 1) are two VALUE seams; the slot
// stores the selected one (null when unbound).
using CdBuffLoadFileFn = void* (*)(uint32_t file_id, uint32_t cb_const, char* buf);
inline CdBuffLoadFileFn s_cdBuffLoadFileFast = nullptr;   // native 0x1ad091
inline CdBuffLoadFileFn s_cdBuffLoadFileFinal = nullptr;  // native 0x1acf91
inline void bindCdBuffLoadFileFast(CdBuffLoadFileFn f) {
    s_cdBuffLoadFileFast = f;
}
inline void bindCdBuffLoadFileFinal(CdBuffLoadFileFn f) {
    s_cdBuffLoadFileFinal = f;
}

// GetStageMapDatFile() @ 0x1a0f68 — the map dat file id.
using GetStageMapDatFileFn = uint32_t (*)();
inline GetStageMapDatFileFn s_getStageMapDatFile = nullptr;  // 0x1a0f68
inline void bindGetStageMapDatFile(GetStageMapDatFileFn f) {
    s_getStageMapDatFile = f;
}

// GetStageAnimDatFile() @ 0x1a0f88 — the anim dat file id; -1 (checked with
// adds r3, r0, #1; beq) means the stage has no anim data.
using GetStageAnimDatFileFn = int32_t (*)();
inline GetStageAnimDatFileFn s_getStageAnimDatFile = nullptr;  // 0x1a0f88
inline void bindGetStageAnimDatFile(GetStageAnimDatFileFn f) {
    s_getStageAnimDatFile = f;
}

// CdGetQueueID() @ 0x1aca88 — the queue id of the just-queued file.
using CdGetQueueIDFn = uint32_t (*)();
inline CdGetQueueIDFn s_cdGetQueueID = nullptr;  // 0x1aca88
inline void bindCdGetQueueID(CdGetQueueIDFn f) { s_cdGetQueueID = f; }

// CheckSpecialModel() @ 0x1ef278 — the last operation of Map_Read.
using CheckSpecialModelFn = void (*)();
inline CheckSpecialModelFn s_checkSpecialModel = nullptr;  // 0x1ef278
inline void bindCheckSpecialModel(CheckSpecialModelFn f) {
    s_checkSpecialModel = f;
}

// ── Fixed string data (hexdump-verified at 0x42c530/0x42c53c) ───────────────
static const char kMapDatFmt[] = "8 MAPDAT_%d";    // 0x42c530
static const char kAnimDatFmt[] = "8 animdat_%d";  // 0x42c53c

// ── The MapTexList record (32-bit offsets in comments; 64-bit re-impl) ──────
// @ 0x6d8b30 (start) / 0x6d8b34 (end) / 0x6d8b38 (capacity): a three-pointer
// std::vector over an array of vtable objects (the inner textures; each
// element's first word is a vtable). In the original the elements are 4-byte
// pointers (the end += 4 at 0x1ee110, count = (end-start)/4); on the host the
// elements are 8-byte void*, so pointer arithmetic yields the element count
// and one element is sizeof(void*).
struct MapTexList {
    void* start;    // @0x6d8b30 (+0x30 from the 0x6d8b00 base)
    void* end;      // @0x6d8b34 (+0x34)
    void* capacity;  // @0x6d8b38 (+0x38)
};
static_assert(offsetof(MapTexList, start) == 0x0,
              "MapTexList.start offset drift");
static_assert(offsetof(MapTexList, end) == kPtr,
              "MapTexList.end @ kPtr offset drift");
static_assert(offsetof(MapTexList, capacity) == 2 * kPtr,
              "MapTexList.capacity @ 2*kPtr offset drift");
static_assert(sizeof(MapTexList) == 3 * kPtr,
              "MapTexList is exactly three host pointers (3*kPtr)");

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
// The four data handles are host pointers (32-bit heap pointers in the
// original); Map_Read only ever writes them THROUGH the P slots (the load
// section stores *ReadMapDataP / *ReadAnimDataP).
inline uint32_t* p_readCheck        = nullptr;  // 0x6d8b00
inline void**    p_readMapData      = nullptr;  // 0x6d8b08
inline void**    p_readAnimData     = nullptr;  // 0x6d8b0c
inline void**    p_readAnimDataNext = nullptr;  // 0x6d8b10
inline void**    p_readMapDataNext  = nullptr;  // 0x6d8b14
// The two pointer slots hold a host pointer to the active handle word.
inline void**    p_readAnimDataP    = nullptr;  // 0x6d8b18
inline void**    p_readMapDataP     = nullptr;  // 0x6d8b1c
inline uint32_t* p_mapDataID        = nullptr;  // 0x6d8b20
inline uint32_t* p_animDataID       = nullptr;  // 0x6d8b24
// CurrentStage holds the stage table address (compared to the seam's return
// and dereferenced at +0x4c), so it is a host pointer here (map_free_2.h
// stores 0 to it and models it as a word — same address, same name).
inline void**    p_currentStage     = nullptr;  // 0x6d8b28
inline void**    p_mapAar           = nullptr;  // 0x6d8b2c
inline MapTexList* p_mapTexList     = nullptr;  // 0x6d8b30
// The cdBuffLoadFile code* slot: a slot pointer to the code-pointer word.
inline CdBuffLoadFileFn* p_cdBuffLoadFile = nullptr;  // 0x6d8b3c
// strr @ 0x6f25b0 — the sprintf destination buffer (a bindable char* seam).
inline char**    p_strr             = nullptr;  // 0x6f25b0

// Read a host pointer stored at (base + off) — the original's
// `ldr rX, [rY, #off]` on the object fields (wrapper+0x30, inner+0x4,
// texWrapper+0x40, tex+0x4, stage+0x4c).
inline void* fieldPtr(const void* base, size_t off) {
    const void* word = *reinterpret_cast<const void* const*>(
        reinterpret_cast<const uint8_t*>(base) + off);
    return const_cast<void*>(word);
}

// L_fast (0x1ee040-0x50): the three slot stores, in assembly order —
// cdBuffLoadFile = 0x1ad091, ReadMapDataP = &ReadMapData_Next (0x1ee188),
// ReadAnimDataP = &ReadAnimData_Next (0x6d8b14 - 4).
inline void setFastSlots() {
    if (p_cdBuffLoadFile) *p_cdBuffLoadFile = s_cdBuffLoadFileFast;
    if (p_readMapDataP)  *p_readMapDataP  = p_readMapDataNext;
    if (p_readAnimDataP) *p_readAnimDataP = p_readAnimDataNext;
}
// L_final (0x1ee152-162): the three slot stores, in assembly order —
// cdBuffLoadFile = 0x1acf91, ReadMapDataP = &ReadMapData (0x1ee18c),
// ReadAnimDataP = &ReadAnimData (0x6d8b08 + 4).
inline void setFinalSlots() {
    if (p_cdBuffLoadFile) *p_cdBuffLoadFile = s_cdBuffLoadFileFinal;
    if (p_readMapDataP)  *p_readMapDataP  = p_readMapData;
    if (p_readAnimDataP) *p_readAnimDataP = p_readAnimData;
}

}  // namespace mapread_detail

// ── Map_Read (0x1edf9d) — the byte-exact port ───────────────────────────────
// Original: void Map_Read(int param_1). Reads/writes process-globals (and the
// stage table the seam returns); the impl takes just the original int.
inline void impl_Map_Read(int param_1) {
    namespace mr = mapread_detail;

    // 0x1edfac: r7 = getReadStageDataAddr()  [SEAM]
    void* stage =
        mr::s_getReadStageDataAddr ? mr::s_getReadStageDataAddr() : nullptr;
    // 0x1edfb0: r3 = CurrentStage (0x6d8b28)
    void* currentStage = mr::p_currentStage ? *mr::p_currentStage : nullptr;
    // 0x1edfb4/6: cmp r0, r3; beq → L_same (0x1ee17a)

    if (stage == currentStage) {
        // L_same (0x1ee17a/c): readCheck = 0
        if (mr::p_readCheck) *mr::p_readCheck = 0;
        // 0x1ee17e/82: param_1 != 0 → the L_fast slot setup (0x1ee040); else
        // L_final (0x1ee152). NOTE the jump lands at 0x1ee040, AFTER the
        // readCheck=0 that sits at 0x1ee03e on the other entry.
        if (param_1 != 0) {
            mr::setFastSlots();
        } else {
            mr::setFinalSlots();
        }
    } else if (param_1 != 0) {
        // 0x1edfba/be → L_fast (0x1ee03c): readCheck = 0 (0x1ee03e), then
        // falls through into the FAST slot stores.
        if (mr::p_readCheck) *mr::p_readCheck = 0;
        mr::setFastSlots();
    } else {
        // ── STAGE CHANGE, param_1 == 0 ──────────────────────────────────────
        // 0x1edfc0: r0 = MapAar (0x6d8b2c)
        void* mapAar = mr::p_mapAar ? *mr::p_mapAar : nullptr;
        // 0x1edfc2: CurrentStage = stage
        if (mr::p_currentStage) *mr::p_currentStage = stage;
        // 0x1edfc4/ca: if (MapAar) MapAar->vtbl+8(MapAar)  [SEAM] — NOTE:
        // MapAar is NOT nulled afterwards (unlike Map_Free); the next value
        // written to it is the leftover-store at L_adv, if ever reached.
        if (mapAar != nullptr && mr::s_mapAarClose)
            mr::s_mapAarClose(mapAar);

        // 0x1edfcc..0x1edfee: the reverse-order release loop — count =
        // element count; visits start[count-1] down to start[0], calling each
        // element's vtbl+8 (the 0x40000000 bias idiom is the original's way
        // of walking those offsets; the observable order is LAST → FIRST).
        if (mr::p_mapTexList) {
            void** start = static_cast<void**>(mr::p_mapTexList->start);
            void** end   = static_cast<void**>(mr::p_mapTexList->end);
            const ptrdiff_t count = end - start;
            for (ptrdiff_t i = count - 1; i >= 0; --i) {
                if (mr::s_texRelease) mr::s_texRelease(start[i]);
            }
        }
        // 0x1edff0: r2 = [stage+0x4c] — the null-terminated archive-name list
        const char* const* list =
            stage != nullptr
                ? reinterpret_cast<const char* const*>(mr::fieldPtr(stage, 0x4c))
                : nullptr;
        // 0x1edff2: MapTexList.end = MapTexList.start [collapse the list]
        if (mr::p_mapTexList) mr::p_mapTexList->end = mr::p_mapTexList->start;

        if (list != nullptr) {
            const char* const* cursor = list;
            // 0x1edff4: r0 = [list+0] — the first archive name; 0x1edff6/8:
            // null → L_final_entry.
            const char* name = *cursor;
            if (name != nullptr) {
                for (;;) {
                    // L_try (0x1ee014): wrapper = ALArchiveImp::CreateTry(name)
                    void* wrapper = mr::s_alArchiveCreateTry
                                         ? mr::s_alArchiveCreateTry(name)
                                         : nullptr;
                    // 0x1ee018: r6 = [wrapper+0x30] — the inner archive
                    void* inner =
                        wrapper != nullptr ? mr::fieldPtr(wrapper, 0x30)
                                           : nullptr;
                    if (inner == nullptr && wrapper != nullptr) {
                        // L_open (0x1ee170/72/74): wrapper->vtbl+0(wrapper)
                        if (mr::s_archiveOpen) mr::s_archiveOpen(wrapper);
                        // 0x1ee176: r6 = [wrapper+0x30] — reloaded post-open
                        inner = mr::fieldPtr(wrapper, 0x30);
                    }
                    // 0x1ee022/24/26/28/2a: progress =
                    // reader->vtbl+38(reader, 0)  [SEAM]
                    uint32_t progress = 0;
                    if (inner != nullptr) {
                        void* reader = mr::fieldPtr(inner, 0x4);
                        if (reader != nullptr && mr::s_readerGetProgress)
                            progress = mr::s_readerGetProgress(reader, 0);
                    }
                    // 0x1ee02c/30/34/36: the bitwise readiness gate —
                    // (progress & 0xff000000) == 0x40000000; on ready r5 = 0
                    // (the texture index).
                    if ((progress & 0xff000000u) == 0x40000000u) {
                        // 0x1ee036: r5 = 0 — the texture index
                        uint32_t idx = 0;
                        for (;;) {
                            // L_texcnt (0x1ee114/16/18/1a): count =
                            // reader->vtbl+40(reader)  [SEAM] — re-fetched on
                            // every iteration (the reader too, 0x1ee114).
                            void* reader =
                                inner != nullptr ? mr::fieldPtr(inner, 0x4)
                                                 : nullptr;
                            uint32_t count = 0;
                            if (reader != nullptr && mr::s_readerTexCount)
                                count = mr::s_readerTexCount(reader);
                            // 0x1ee11c/20: cmp r5, r0; bcs → L_close
                            // (idx >= count, unsigned)
                            if (idx >= count) break;
                            // 0x1ee11e/22/24/26/28: pr =
                            // reader->vtbl+38(reader, idx)  [SEAM]
                            uint32_t pr = 0;
                            if (reader != nullptr && mr::s_readerGetProgress)
                                pr = mr::s_readerGetProgress(reader, idx);
                            // 0x1ee12a: id = pr & 0x00ffffff
                            const uint32_t id = pr & 0x00ffffffu;
                            // 0x1ee12e: texWrapper = ALTextureImp::CreateTry(id)
                            void* texWrapper = mr::s_alTextureCreateTry
                                                   ? mr::s_alTextureCreateTry(id)
                                                   : nullptr;
                            // 0x1ee132: tex = [texWrapper+0x40]
                            void* tex =
                                texWrapper != nullptr
                                    ? mr::fieldPtr(texWrapper, 0x40)
                                    : nullptr;
                            if (tex == nullptr && texWrapper != nullptr) {
                                // L_texopen (0x1ee0e8/ea/ec):
                                // texWrapper->vtbl+0(texWrapper)  [SEAM]
                                if (mr::s_texWrapperOpen)
                                    mr::s_texWrapperOpen(texWrapper);
                                // 0x1ee0ee: tex = [texWrapper+0x40] — reload
                                tex = mr::fieldPtr(texWrapper, 0x40);
                            }
                            if (tex != nullptr) {
                                // L_texuse (0x1ee0f2): r0 = p = [tex+4];
                                // 0x1ee0f4: r1 = 1
                                void* p = mr::fieldPtr(tex, 0x4);
                                // 0x1ee0f8/fa/fc: p->vtbl+70(p, 1)  [SEAM]
                                if (p != nullptr && mr::s_texInner0x70)
                                    mr::s_texInner0x70(p, 1);
                                // 0x1ee0f6: local = tex (the stack element
                                // the vector push uses)
                                void* local = tex;
                                if (mr::p_mapTexList != nullptr) {
                                    if (mr::p_mapTexList->end ==
                                        mr::p_mapTexList->capacity) {
                                        // L_empl (0x1ee166/68/6a):
                                        // _M_emplace_back_aux(&MapTexList,
                                        // &local)  [SEAM] — the vector grows
                                        // its own end; 0x1ee16e jumps
                                        // straight to the idx++.
                                        if (mr::s_emplaceBackAux)
                                            mr::s_emplaceBackAux(
                                                reinterpret_cast<void*>(
                                                    mr::p_mapTexList),
                                                &local);
                                    } else {
                                        // 0x1ee106/108/10a: if (end != 0)
                                        // *end = tex
                                        if (mr::p_mapTexList->end != nullptr)
                                            *reinterpret_cast<void**>(
                                                mr::p_mapTexList->end) = tex;
                                        // 0x1ee10c/10e/110: end += 4 — one
                                        // 32-bit element in the original; one
                                        // host pointer here.
                                        mr::p_mapTexList->end =
                                            reinterpret_cast<void*>(
                                                reinterpret_cast<char*>(
                                                    mr::p_mapTexList->end) +
                                                sizeof(void*));
                                    }
                                }
                            }
                            // 0x1ee112: r5 += 1
                            idx++;
                        }
                        // L_close (0x1ee13c/3e/140/142): inner->vtbl+8(inner)
                        if (inner != nullptr && mr::s_archiveClose)
                            mr::s_archiveClose(inner);
                        // 0x1ee144: r0 = [r8+4]! — next archive name;
                        // 0x1ee148/4a: null → L_final_entry, else L_try
                        cursor++;
                        name = *cursor;
                        if (name == nullptr) break;
                    } else {
                        // L_adv (0x1ee008): MapAar = r6 — the leftover
                        // register holding the PREVIOUS (not-ready)
                        // archive's inner pointer. The store precedes the
                        // next-name fetch at 0x1ee00a (trap 2); it is NOT
                        // moved after the next CreateTry.
                        if (mr::p_mapAar) *mr::p_mapAar = inner;
                        // 0x1ee00a: r0 = [r8+4]!; 0x1ee00e/10: null →
                        // L_final_entry, else L_try
                        cursor++;
                        name = *cursor;
                        if (name == nullptr) break;
                    }
                }
            }
        }
        // L_final_entry (0x1ee14e/50): readCheck = 0, then L_final
        if (mr::p_readCheck) *mr::p_readCheck = 0;
        mr::setFinalSlots();
    }

    // ── L_load (0x1ee052): the load section — every path converges here ────
    // 0x1ee052-68: sprintf(strr (0x6f25b0), "8 MAPDAT_%d" (0x42c530),
    // param_1)  [SEAM]
    {
        char* str = mr::p_strr ? *mr::p_strr : nullptr;
        if (mr::s_sprintf && str != nullptr)
            mr::s_sprintf(str, mr::kMapDatFmt, param_1);
    }
    // 0x1ee06c: r6 = ReadMapDataP (the slot VALUE, 0x6d8b1c) — in the host
    // that value is the address of the active map handle word.
    void* mapP = mr::p_readMapDataP ? *mr::p_readMapDataP : nullptr;
    // 0x1ee072: r7 = cdBuffLoadFile (the slot VALUE, 0x6d8b3c)
    mapread_detail::CdBuffLoadFileFn cd =
        mr::p_cdBuffLoadFile ? *mr::p_cdBuffLoadFile : nullptr;
    // 0x1ee074: r0 = GetStageMapDatFile()  [SEAM]
    uint32_t mapFile =
        mr::s_getStageMapDatFile ? mr::s_getStageMapDatFile() : 0;
    // 0x1ee078-88: r0 = (*cdBuffLoadFile)(mapFile, 0x1ed9a9, strr);
    // 0x1ee08a: *ReadMapDataP = r0 — the store follows the call's result
    // (skipped with the call when the seam is unbound).
    {
        char* str = mr::p_strr ? *mr::p_strr : nullptr;
        if (cd) {
            void* h = cd(mapFile, 0x1ed9a9u, str);
            if (mapP) *reinterpret_cast<void**>(mapP) = h;
        }
    }
    // 0x1ee08c: r0 = CdGetQueueID()  [SEAM]; 0x1ee090: r3 = readCheck
    uint32_t mapId = mr::s_cdGetQueueID ? mr::s_cdGetQueueID() : 0;
    uint32_t rc = mr::p_readCheck ? *mr::p_readCheck : 0;
    // 0x1ee092: MapDataID = r0; 0x1ee094/96: readCheck = r3 + 1
    if (mr::p_mapDataID) *mr::p_mapDataID = mapId;
    if (mr::p_readCheck) *mr::p_readCheck = rc + 1;
    // 0x1ee098: r0 = GetStageAnimDatFile()  [SEAM]; 0x1ee09e: r4 = r0
    int32_t animFile =
        mr::s_getStageAnimDatFile ? mr::s_getStageAnimDatFile() : 0;
    // 0x1ee09c/a0: adds r3, r0, #1; beq → L_chk (r0 == -1 skips the anim)
    if (animFile != -1) {
        // 0x1ee0a2-b4: sprintf(strr, "8 animdat_%d" (0x42c53c), param_1)
        char* str = mr::p_strr ? *mr::p_strr : nullptr;
        if (mr::s_sprintf && str != nullptr)
            mr::s_sprintf(str, mr::kAnimDatFmt, param_1);
        // 0x1ee0b8: r6 = ReadAnimDataP (the slot VALUE, 0x6d8b18) — the
        // address of the active anim handle word; 0x1ee0c2: r3 =
        // cdBuffLoadFile (the slot VALUE, reloaded)
        void* animP = mr::p_readAnimDataP ? *mr::p_readAnimDataP : nullptr;
        mapread_detail::CdBuffLoadFileFn cd2 =
            mr::p_cdBuffLoadFile ? *mr::p_cdBuffLoadFile : nullptr;
        // 0x1ee0cc/ce: r0 = (*cdBuffLoadFile)(animFile, 0x1ed9a9, strr);
        // 0x1ee0d0: *ReadAnimDataP = r0
        if (cd2) {
            void* h = cd2(static_cast<uint32_t>(animFile), 0x1ed9a9u, str);
            if (animP) *reinterpret_cast<void**>(animP) = h;
        }
        // 0x1ee0d2: r0 = CdGetQueueID(); 0x1ee0d6: r3 = readCheck
        uint32_t animId = mr::s_cdGetQueueID ? mr::s_cdGetQueueID() : 0;
        uint32_t rc2 = mr::p_readCheck ? *mr::p_readCheck : 0;
        // 0x1ee0d8: AnimDataID = r0; 0x1ee0da/dc: readCheck = r3 + 1
        if (mr::p_animDataID) *mr::p_animDataID = animId;
        if (mr::p_readCheck) *mr::p_readCheck = rc2 + 1;
    }
    // L_chk (0x1ee0de): CheckSpecialModel()  [SEAM]
    if (mr::s_checkSpecialModel) mr::s_checkSpecialModel();
}

}  // namespace dgf