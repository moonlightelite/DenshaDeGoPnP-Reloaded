// src/graphics/init_kanji.h — the byte-exact port of initKanji (0x1e1cd1),
// the kanji glyph rendering engine boot (the Shift-JIS text renderer, the
// kandb.cpp source cluster). It is called once at startup with the glyph-slot
// pool size (the native_ports.h:8663 stub is simplified to 0 args; the
// original takes the pool size in r0 — see the UNBOUND note for the forwarder).
//
// It opens a dedicated render window (WinOpen(0x16)), streams two font-data
// files from disc via CdBuffLoadFile ("2 kanjibase" = the glyph atlas image /
// CLUT, "2 kanjipack" = the packed metadata read via DatGetTag), uploads the
// atlas as two GPU texture handles that share one loaded image
// (permanentword_txm at the kanjiSys base 0x6d6548 and tempword_txm at
// 0x5c8998, both via CreateALTexture), renders the atlas into the permanent
// texture (FontTransImage), then allocates a circular pool of slotCount glyph
// slots (0x50 = 80 bytes each; kmBuff / kmBuff_end / kmBuff_search) with each
// slot pre-tagged with a sequential u16 index and the 0xffff empty sentinel,
// zeroes the tempwordChk[] in-use table, and spawns the dedicated __prockanji
// background task (ttStartTask).
//
// Source of truth: Ghidra program `dgf` — initKanji @ 0x1e1cd1 (Thumb label;
// the disassembly lists the entry at 0x1e1cd0, 190 instructions, body to
// 0x1e1ef8; the two literal-pool words 0x1e1efc = 0x5c89a8 and
// 0x1e1f00 = 0x6d65d8 are DATA, verified). Raw disassembly (GROUND TRUTH)
// verified instruction-by-instruction:
//
// 001e1cd0: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
// 001e1cd4: mov r10, r0            │ r10 = slotCount (param_1)
// 001e1cd6: sub sp, #0x24
// 001e1cd8: movw r8, #0x6548       ┐
// 001e1cde: movt r8, #0x6d         │ r8 = 0x6d6548 (kanjiSys base)
// 001e1cdc: movs r0, #0x16
// 001e1ce2: bl 0x00195acc          │ WinOpen(0x16) -> r0 = win
// 001e1ce8: str.w r0, [r8,#0x58]   │ kanjiSys+0x58 = win
// 001e1ce6: movs r1, #0x2
// 001e1cec: bl 0x00195d20          │ WinSetClearType(win, 2)
// 001e1cf0: ldr.w r0, [r8,#0x58]
// 001e1cf4: mov.w r1, #0x30000
// 001e1cf8: bl 0x00195dbc          │ WinSetTEST(win, 0x30000)
// 001e1cfc: movw r3, #0x834c       ┐
// 001e1d04: movt r3, #0x6c         │ r3 = 0x6c834c (ZBUF_PSM)
// 001e1d00: ldr.w r0, [r8,#0x58]   │ r0 = win
// 001e1d0a: ldr r1, [r3,#0x0]      │ r1 = ZBUF_PSM
// 001e1d10: lsls r1, r1, #0x18     │ r1 = ZBUF_PSM << 24
// 001e1d12: orr r1, r1, #0x8c      │ r1 = (ZBUF_PSM << 24) | 0x8c
// 001e1d16: bl 0x00195dc8          │ WinSetZBUF(win, r1)
// 001e1d1a: movw r2, #0xaa90       ┐
// 001e1d20: movt r2, #0x42         │ r2 = 0x42aa90 ("2 kanjibase")
// 001e1d1e: movs r1, #0x0
// 001e1d24: movs r0, #0x6
// 001e1d26: bl 0x001acf90          │ CdBuffLoadFile(6, 0, "2 kanjibase") -> txm
// 001e1d2a: movw r2, #0xaa9c       ┐
// 001e1d30: movt r2, #0x42         │ r2 = 0x42aa9c ("2 kanjipack")
// 001e1d2e: movs r1, #0x0
// 001e1d34: str r0, [sp,#0x18]     │ local txm slot = txm
// 001e1d36: movs r0, #0x7
// 001e1d38: bl 0x001acf90          │ CdBuffLoadFile(7, 0, "2 kanjipack") -> pack
// 001e1d3c: mov r4, r0             │ r4 = pack
// 001e1d3e: bl 0x001ad198          │ CdSyncRead()
// 001e1d44: str.w r4, [r8,#0x5c]   │ kanjiSys+0x5c = pack
// 001e1d42: mov r0, r4
// 001e1d48: bl 0x001b1d90          │ DatGetTag(pack) -> r0 = tag
// 001e1d4c: mov r4, r0             │ r4 = tag
// 001e1d4e: ldr r3, [sp,#0x18]     │ r3 = txm
// 001e1d50: ldr r6, [r4,#0x8]      │ r6 = tag[2]
// 001e1d52: ldr r7, [r4,#0x0]      │ r7 = tag[0]
// 001e1d54: ldrsh.w r2, [r3,#0x6]  │ r2 = (short)(txm+6)  (texID1)
// 001e1d58: mov r1, r3             │ r1 = txm
// 001e1d5a: ldrsh.w r3, [r3,#0xe]  │ r3 = (short)(txm+0xe) (texID1 hi)
// 001e1d5e: str.w r6, [r8,#0x64]   │ kanjiSys+0x64 = tag[2]
// 001e1d62: ldr r6, [r4,#0x10]     │ r6 = tag[4]
// 001e1d64: ldr r4, [r4,#0x18]     │ r4 = tag[6]
// 001e1d66: ldr.w r0, [r8,#0x58]   │ r0 = win
// 001e1d6a: str.w r6, [r8,#0x68]   │ kanjiSys+0x68 = tag[4]
// 001e1d6e: str r5, [sp,#0x0]      │ [sp+0] = 0 (TxmAddTransPacket 5th arg)
// 001e1d70: movw r5, #0x8998       ┐
// 001e1d78: movt r5, #0x5c         │ r5 = 0x5c8998 (tempword_txm base)
// 001e1d74: str.w r7, [r8,#0x60]   │ kanjiSys+0x60 = tag[0]
// 001e1d7c: str.w r4, [r8,#0x6c]   │ kanjiSys+0x6c = tag[6]
// 001e1d80: bl 0x001974c8          │ TxmAddTransPacket(win, txm, texID0, texID1, 0)
// 001e1d84: ldr.w r0, [r8,#0x58]
// 001e1d88: bl 0x0019637c          │ WinAddTexFlushF(win)
// 001e1d8c: movs r0, #0x1
// 001e1d8e: bl 0x00198e1c          │ ttDelayTask(1)
// 001e1d92: ldr r4, [sp,#0x18]     │ r4 = txm
// 001e1d94: ldr r0, [r4,#0x0]      ┐
// 001e1d96: ldr r1, [r4,#0x4]      │ txm[0..3]
// 001e1d98: ldr r2, [r4,#0x8]      │
// 001e1d9a: ldr r3, [r4,#0xc]      │
// 001e1d9c: stm.w r11, {r0,r1,r2,r3} │ WRITEBACK: store 16B to 0x6d6548,
//                                  │ r11 -> 0x6d6558 (the TXM head copy; the
//                                  │ decompiler confirms the CLUT loop below
//                                  │ starts at +0x10, so this is writeback)
// 001e1da0: mov r0, r4
// 001e1da2: ldrb r7, [r4,#0x8]     │ r7 = (u8)(txm+8)
// 001e1da4: ldrb r6, [r4,#0x9]     │ r6 = (u8)(txm+9)
// 001e1da6: ldrh r1, [r4,#0xa]     │ r1 = (u16)(txm+0xa)
// 001e1da8: ldrh r2, [r4,#0xc]     │ r2 = (u16)(txm+0xc)
// 001e1daa: ldrh r3, [r4,#0xe]     │ r3 = (u16)(txm+0xe)
// 001e1dac: strb r6, [r5,#0x9]     │ tempword_txm+0x09 = txm[9]
// 001e1dae: strb r7, [r5,#0x8]     │ tempword_txm+0x08 = txm[8]
// 001e1db0: strh r1, [r5,#0xa]     │ tempword_txm+0x0a = txm[0xa]
// 001e1db2: strh r2, [r5,#0xc]     │ tempword_txm+0x0c = txm[0xc]
// 001e1db4: strh r3, [r5,#0xe]     │ tempword_txm+0x0e = txm[0xe]
// 001e1db6: bl 0x0019741c          │ TxmGetClutAddress(txm) -> r0 = clut
// 001e1dba: mov r4, r0             │ r4 = clut
// 001e1dbc: add.w r6, r0, #0x40    │ r6 = clut + 0x40 (CLUT loop-1 end)
// 001e1dc0: ldr r0, [r4,#0x0]      ┐
// 001e1dc2: adds r4, #0x10         │
// 001e1dc4: ldr.w r1, [r4,#-0xc]   │ clut[0..3]
// 001e1dc8: mov r5, r11            │ r5 = 0x6d6558 (CLUT loop-1 dest, = r11)
// 001e1dca: ldr.w r2, [r4,#-0x8]   │
// 001e1dce: add.w r11, r11, #0x10  │ dest += 16
// 001e1dd2: ldr.w r3, [r4,#-0x4]   │
// 001e1dd6: cmp r4, r6             │ src vs clut+0x40
// 001e1dd8: stmia r5!, {r0,r1,r2,r3} │ 16B to dest (4 iters = 64B to 0x6d6558)
// 001e1dda: bne 0x001e1dc0
// 001e1ddc: ldr r6, [0x001e1efc]   │ r6 = 0x5c89a8 (CLUT loop-2 dest literal)
// 001e1dde: ldr r0, [sp,#0x18]     │ r0 = txm
// 001e1de0: bl 0x0019741c          │ TxmGetClutAddress(txm) -> r0 = clut (AGAIN)
// 001e1de4: mov r4, r0
// 001e1de6: add.w r7, r0, #0x40    │ r7 = clut + 0x40 (CLUT loop-2 end)
// 001e1dea: ldr r0, [r4,#0x0]      ┐
// 001e1dec: adds r4, #0x10         │
// 001e1dee: ldr.w r1, [r4,#-0xc]   │ clut[0..3]
// 001e1df2: mov r5, r6             │ r5 = dest
// 001e1df4: ldr.w r2, [r4,#-0x8]   │
// 001e1df8: adds r6, #0x10         │ dest += 16
// 001e1dfa: ldr.w r3, [r4,#-0x4]   │
// 001e1dfe: cmp r4, r7
// 001e1e00: stmia r5!, {r0,r1,r2,r3} │ 16B to dest (4 iters = 64B to 0x5c89a8)
// 001e1e02: bne 0x001e1dea
// 001e1e04: movw r6, #0x6548       ┐
// 001e1e0a: movt r6, #0x6d         │ r6 = 0x6d6548
// 001e1e08: movs r1, #0x0          │ r1 = r2 = 0
// 001e1e0e: mov r2, r1
// 001e1e10: mov r0, r6
// 001e1e12: add r4, sp,#0x20
// 001e1e14: bl 0x00197a2c          │ CreateALTexture(&permanentword_txm, 0, 0)
// 001e1e1a: movw r0, #0x8998       ┐
// 001e1e20: movt r0, #0x5c         │ r0 = 0x5c8998
// 001e1e18: movs r1, #0x0          │ r1 = r2 = 0
// 001e1e1e: mov r2, r1
// 001e1e24: bl 0x00197a2c          │ CreateALTexture(&tempword_txm, 0, 0)
// 001e1e28: ldr.w r2, [r4,#-0x8]!  │ r2 = txm (reload); r4 = sp+0x18 (&txm slot)
// 001e1e2c: add.w r10, r10, r10, lsl #0x2 │ r10 = slotCount * 5
// 001e1e30: ldr.w r5, [r9,#0x58]   │ r5 = win
// 001e1e34: ldrsh.w r8, [r2,#0x4]  │ r8 = (short)(txm+4) (height0)
// 001e1e38: mov r0, r2
// 001e1e3a: ldrsh.w r9, [r2,#0x2]  │ r9 = (short)(txm+2) (width0)
// 001e1e3e: bl 0x001973f0          │ TxmGetImageAddress(txm) -> r0 = image
// 001e1e42: mov r7, r0             │ r7 = image
// 001e1e44: mov r0, r6             │ r0 = 0x6d6548
// 001e1e46: bl 0x001978bc          │ GetALTexture(&permanentword_txm) -> altx
// 001e1e4a: mov.w lr, #0x3f00      │ 0x3f00 (FontTransImage arg)
// 001e1e4e: movs r1, #0x0          │ x = 0
// 001e1e50: mov.w r2, #0x100       │ 0x100
// 001e1e54: mov r3, r9             │ r3 = width0
// 001e1e56: str.w lr, [sp,#0x8]    │ [sp+0x8] = 0x3f00
// 001e1e5a: str r0, [sp,#0x10]     │ [sp+0x10] = altx
// 001e1e5c: mov r0, r5             │ r0 = win
// 001e1e5e: str r7, [sp,#0xc]      │ [sp+0xc] = image
// 001e1e60: lsl.w r7, r10, #0x4    │ r7 = slotCount * 5 * 16 = slotCount*0x50 = n
// 001e1e64: str r2, [sp,#0x4]      │ [sp+4] = 0x100
// 001e1e66: mov r2, r1             │ y = 0
// 001e1e68: str.w r8, [sp,#0x0]    │ [sp+0] = height0
// 001e1e6c: bl 0x001e2224          │ FontTransImage(win,0,0,width0,height0,0x100,
//                                  │   0x3f00, image, altx)
// 001e1e70: mov r0, r4             │ r0 = &txm slot
// 001e1e72: bl 0x001ad340          │ XfreeN(&txm)  (frees the kanjibase handle)
// 001e1e76: movw r1, #0xaaa8       ┐
// 001e1e7c: movt r1, #0x42         │ r1 = 0x42aaa8 ("2 kanjiman")
// 001e1e7a: movs r2, #0x10         │ align = 0x10
// 001e1e80: mov r0, r7             │ r0 = n = slotCount*0x50
// 001e1e82: bl 0x001ad2d8          │ XmallocAlign(n, "2 kanjiman", 0x10) -> s
// 001e1e86: mov r4, r0             │ r4 = s
// 001e1e88: cbz r0, 0x001e1ef4     │ if (s == null) -> epilogue
// 001e1e8a: adds r5, r0, r7        │ r5 = s + n (kmBuff_end)
// 001e1e8c: mov r2, r7             │ r2 = n (memset size)
// 001e1e8e: movs r1, #0x0          │ r1 = 0 (memset value)
// 001e1e90: str.w r0, [r6,#0x88]   │ kanjiSys+0x88 = s (kmBuff_search)
// 001e1e94: str r0, [r6,#0x50]     │ kanjiSys+0x50 = s (kmBuff)
// 001e1e96: str r5, [r6,#0x54]     │ kanjiSys+0x54 = s+n (kmBuff_end)
// 001e1e98: blx 0x0017c378         │ memset(s, 0, n)
// 001e1e9c: cmp r4, r5             │ s vs s+n
// 001e1e9e: beq 0x001e1ece         │ if (n == 0) skip the slot loop
// 001e1ea0: add.w r3, r4, #0x50    │ r3 = s + 0x50 (first slot end)
// 001e1ea4: add.w r0, r4, #0xa0    │ r0 = s + 0xa0
// 001e1ea8: subs r5, r5, r3        │ r5 = n - 0x50
// 001e1eaa: movs r2, #0x0          │ r2 = 0 (the index)
// 001e1eac: bic r5, r5, #0xf       │ r5 = (n-0x50) & ~0xf (= n-0x50, n is a
//                                  │   multiple of 0x50)
// 001e1eb0: mov r4, r2             │ r4 = 0 (the +0x0c zero)
// 001e1eb2: add r0, r5             │ r0 = s + n + 0x50 (slot loop end)
// 001e1eb4: movw r1, #0xffff       │ r1 = 0xffff (the sentinel)
// 001e1eb8: strh r2, [r3,#-0x4c]   │ slot_k+0x04 = index (u16)
// 001e1ebc: adds r3, #0x50         │ r3 += 0x50
// 001e1ebe: strh r1, [r3,#-0x9a]   │ slot_k+0x06 = 0xffff (u16)
// 001e1ec2: adds r2, #0x1          │ index++
// 001e1ec4: str.w r4, [r3,#-0x94]  │ slot_k+0x0c = 0 (u32)
// 001e1ec8: cmp r3, r0             │ slot end vs s+n+0x50
// 001e1eca: uxth r2, r2            │ index = (u16)(index+1)
// 001e1ecc: bne 0x001e1eb8         │ loop (slotCount iters)
// 001e1ece: movs r1, #0x0          │
// 001e1ed0: movs r2, #0xd2         │ size = 0xd2 (210)
// 001e1ed2: ldr r0, [0x001e1f00]   │ r0 = 0x6d65d8 (tempwordChk base literal)
// 001e1ed4: blx 0x0017c378         │ memset(tempwordChk, 0, 0xd2)
// 001e1ed8: bl 0x001e2350          │ initKanjiOffsetTable() (= initKanjiSys,
//                                  │   the Thumb entry of 0x1e2351)
// 001e1edc: movs r3, #0x85         │ prio = 0x85
// 001e1ede: movw r1, #0x1b11       ┐
// 001e1ee4: movt r1, #0x1e         │ r1 = 0x1e1b11 (__prockanji entry)
// 001e1ee2: str r3, [sp,#0x0]      │ [sp+0] = 0x85 (ttStartTask 5th arg)
// 001e1ee8: movs r0, #0x2d         │ task id = 0x2d (45)
// 001e1eea: movs r2, #0x0          │ arg0 = 0
// 001e1eec: mov.w r3, #0x2000      │ stack = 0x2000
// 001e1ef0: bl 0x00198d88          │ ttStartTask(0x2d, __prockanji, 0, 0x2000, 0x85)
// 001e1ef4: add sp, #0x24
// 001e1ef6: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   The kanjiSys struct @ 0x6d6548 (the SAME block as permanentword_txm):
//   0x6d6548 +0x00  TXM head (16B, verbatim copy of kanjibase txm[0..3])
//   0x6d6558 +0x10  CLUT (64B, copied from TxmGetClutAddress)
//   0x6d6598 +0x50  kmBuff        ptr — slot pool start
//   0x6d659c +0x54  kmBuff_end    ptr — slot pool end (start + slotCount*0x50)
//   0x6d65a0 +0x58  win           H_WIN — WinOpen(0x16) result
//   0x6d65a4 +0x5c  kanjipack     ptr — CdBuffLoadFile(7,..) handle
//   0x6d65a8 +0x60  tag[0]        u32
//   0x6d65ac +0x64  tag[2]        u32
//   0x6d65b0 +0x68  tag[4]        u32
//   0x6d65b4 +0x6c  tag[6]        u32
//   0x6d65d0 +0x88  kmBuff_search ptr — slot search cursor
//   0x6d65d8 +0x90  tempwordChk[0xd2] bytes — in-use table, zeroed here
//   tempword_txm @ 0x5c8998 (SEPARATE block):
//   0x5c8998 +0x00  TXM head (the first 8 bytes are NOT written here)
//   0x5c89a0 +0x08  txm[8..0xf] (8B, the second TXM-head half)
//   0x5c89a8 +0x10  CLUT (64B, copied from TxmGetClutAddress)
//   Other globals:
//   0x6c834c  ZBUF_PSM   u32 — read once: (ZBUF_PSM << 24) | 0x8c
//   0x42aa90  "2 kanjibase"  C string
//   0x42aa9c  "2 kanjipack"  C string
//   0x42aaa8  "2 kanjiman"   C string
//
// ── Callee side-effects (all are SEAMS in the port) ─────────────────────────
//   WinOpen @ 0x195acc          H_WIN*(int)
//   WinSetClearType @ 0x195d20  void(H_WIN*, int)
//   WinSetTEST @ 0x195dbc       void(H_WIN*, u32)
//   WinSetZBUF @ 0x195dc8       void(H_WIN*, u32)
//   CdBuffLoadFile @ 0x1acf90   void*(int, int, const char*)
//   CdSyncRead @ 0x1ad198       void()
//   DatGetTag @ 0x1b1d90        const u32*(void*)  (>= 7 words read)
//   TxmAddTransPacket @ 0x1974c8 void(H_WIN*, TXM*, int, int, int)
//   WinAddTexFlushF @ 0x19637c  void(H_WIN*)
//   ttDelayTask @ 0x198e1c      void(int)
//   TxmGetClutAddress @ 0x19741c const u32*(TXM*)  (64B read, called x2)
//   CreateALTexture @ 0x197a2c  void(TXM*, int, int)
//   TxmGetImageAddress @ 0x1973f0 void*(TXM*)
//   GetALTexture @ 0x1978bc     void*(TXM*)
//   FontTransImage @ 0x1e2224   void(H_WIN*, x, y, w, h, u32, u32, image, altx)
//   XfreeN @ 0x1ad340           void(void**)  (frees + nulls the slot)
//   XmallocAlign @ 0x1ad2d8     void*(u32, const char*, u32)
//   memset @ 0x17c378           libc (called directly, not a seam)
//   initKanjiOffsetTable @ 0x1e2350 (= initKanjiSys, 0x1e2351) void()
//   ttStartTask @ 0x198d88      void(int id, void* fn, int arg, int stack, int prio)
//
// ── Porting conventions (matching auto_run_init.h / free_car_event_tbl.h) ──
//  * 32-bit ARM -> C++: what is preserved byte-exactly is the BEHAVIOUR
//    (control flow + the exact sequence of operations and their arguments).
//  * The 19 game callees are SEAMS (bindable function pointers). The host
//    binds the real native_ports.h targets at integration; the byte-exact
//    test binds recording fixtures. An unbound seam is skipped.
//  * The process-globals (the kanjiSys block, tempword_txm, ZBUF_PSM) are
//    SEAMS (file-static inline slot pointers). memset is libc (direct call).
//  * The __prockanji task entry passed to ttStartTask is the p_prockanjiTask
//    seam (the host binds it to &impl_prockanji; keeps the two headers
//    independent).
//  * Hardening (not in the original, noted per site): a null kanjiSys /
//    tempword_txm base skips its stores; a null txm / clut / tag skips its
//    reads; the original always dereferences.
//
// ── UNBOUND in the host (not live setup) ────────────────────────────────────
//  The stub dgf::initKanji() in native_ports.h:8663 is replaced at
//  integration by a forwarder. NOTE the stub is simplified to 0 args, but the
//  ORIGINAL takes the glyph-slot pool size in r0 (used for XmallocAlign and
//  the slot loop). The forwarder must therefore be:
//      inline void initKanji(int slotCount) { impl_initKanji(slotCount); }
//  (the stub signature gains the parameter). The seams are bound there
//  (the real WinOpen / CdBuffLoadFile / DatGetTag / Txm* / CreateALTexture /
//  GetALTexture / FontTransImage / XfreeN / XmallocAlign / initKanjiSys /
//  ttStartTask, the session mirrors for the 0x6d6548 kanjiSys block +
//  0x5c8998 tempword_txm + 0x6c834c ZBUF_PSM, and p_prockanjiTask ->
//  &impl_prockanji). Until then the byte-exact test
//  (tests/init_kanji_test.cpp) is the only consumer; it supplies fixtures.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "low4gb.h"  // Windows sub-4GB arena for the 32-bit pool pointers
#if defined(__x86_64__) && (defined(__linux__) || defined(__APPLE__))  // macOS x86_64 (Rosetta, pagezero-less link): MAP_32BIT works
#include <sys/mman.h>
#endif

namespace dgf {

namespace init_kanji_detail {
// Pointer -> low 32 bits (the original's 32-bit store; the host is 64-bit so
// a direct reinterpret_cast<uint32_t> would lose precision).
inline uint32_t asU32(const void* p) {
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
}

// Allocate the kanji glyph pool in the low 4GB (the 32-bit pointer stores
// in the kanjiSys mirror would truncate high-address pointers on 64-bit).
static uint8_t* s_kanjiPoolPtr = nullptr;
static void* kanjiPoolAlloc(uint32_t n) {
#if defined(__x86_64__) && (defined(__linux__) || defined(__APPLE__))  // macOS x86_64 (Rosetta, pagezero-less link): MAP_32BIT works
    void* p = ::mmap(NULL, n, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (p != MAP_FAILED) return p;
#endif
    if (void* w = dgf::low4gb::alloc(n, 16)) return w;  // Windows: sub-4GB arena
    return std::malloc(n); // fallback
}
// ── Function seams (original addresses, exact call shapes) ──────────────────
using WinOpenFn = void* (*)(int);                            // 0x195acc
inline WinOpenFn s_WinOpen = nullptr;
inline void bindWinOpen(WinOpenFn f) { s_WinOpen = f; }

using WinSetClearTypeFn = void (*)(void*, int);              // 0x195d20
inline WinSetClearTypeFn s_WinSetClearType = nullptr;
inline void bindWinSetClearType(WinSetClearTypeFn f) { s_WinSetClearType = f; }

using WinSetTESTFn = void (*)(void*, uint32_t);              // 0x195dbc
inline WinSetTESTFn s_WinSetTEST = nullptr;
inline void bindWinSetTEST(WinSetTESTFn f) { s_WinSetTEST = f; }

using WinSetZBUFFn = void (*)(void*, uint32_t);              // 0x195dc8
inline WinSetZBUFFn s_WinSetZBUF = nullptr;
inline void bindWinSetZBUF(WinSetZBUFFn f) { s_WinSetZBUF = f; }

using CdBuffLoadFileFn = void* (*)(int, int, const char*);   // 0x1acf90
inline CdBuffLoadFileFn s_CdBuffLoadFile = nullptr;
inline void bindCdBuffLoadFile(CdBuffLoadFileFn f) { s_CdBuffLoadFile = f; }

using CdSyncReadFn = void (*)();                             // 0x1ad198
inline CdSyncReadFn s_CdSyncRead = nullptr;
inline void bindCdSyncRead(CdSyncReadFn f) { s_CdSyncRead = f; }

using DatGetTagFn = const uint32_t* (*)(void*);              // 0x1b1d90
inline DatGetTagFn s_DatGetTag = nullptr;
inline void bindDatGetTag(DatGetTagFn f) { s_DatGetTag = f; }

using TxmAddTransPacketFn = void (*)(void*, void*, int, int, int);  // 0x1974c8
inline TxmAddTransPacketFn s_TxmAddTransPacket = nullptr;
inline void bindTxmAddTransPacket(TxmAddTransPacketFn f) { s_TxmAddTransPacket = f; }

using WinAddTexFlushFFn = void (*)(void*);                   // 0x19637c
inline WinAddTexFlushFFn s_WinAddTexFlushF = nullptr;
inline void bindWinAddTexFlushF(WinAddTexFlushFFn f) { s_WinAddTexFlushF = f; }

using ttDelayTaskFn = void (*)(int);                         // 0x198e1c
inline ttDelayTaskFn s_ttDelayTask = nullptr;
inline void bindttDelayTask(ttDelayTaskFn f) { s_ttDelayTask = f; }
using TxmGetClutAddressFn = const uint32_t* (*)(void*);      // 0x19741c
inline TxmGetClutAddressFn s_TxmGetClutAddress = nullptr;
inline void bindTxmGetClutAddress(TxmGetClutAddressFn f) { s_TxmGetClutAddress = f; }

using CreateALTextureFn = void (*)(void*, int, int);         // 0x197a2c
inline CreateALTextureFn s_CreateALTexture = nullptr;
inline void bindCreateALTexture(CreateALTextureFn f) { s_CreateALTexture = f; }

using TxmGetImageAddressFn = void* (*)(void*);               // 0x1973f0
inline TxmGetImageAddressFn s_TxmGetImageAddress = nullptr;
inline void bindTxmGetImageAddress(TxmGetImageAddressFn f) { s_TxmGetImageAddress = f; }

using GetALTextureFn = void* (*)(void*);                     // 0x1978bc
inline GetALTextureFn s_GetALTexture = nullptr;
inline void bindGetALTexture(GetALTextureFn f) { s_GetALTexture = f; }

using FontTransImageFn = void (*)(void*, int, int, int, int, uint32_t, uint32_t, void*, void*);  // 0x1e2224
inline FontTransImageFn s_FontTransImage = nullptr;
inline void bindFontTransImage(FontTransImageFn f) { s_FontTransImage = f; }

using XfreeNFn = void (*)(void**);                           // 0x1ad340
inline XfreeNFn s_XfreeN = nullptr;
inline void bindXfreeN(XfreeNFn f) { s_XfreeN = f; }

using XmallocAlignFn = void* (*)(uint32_t, const char*, uint32_t);  // 0x1ad2d8
inline XmallocAlignFn s_XmallocAlign = nullptr;
inline void bindXmallocAlign(XmallocAlignFn f) { s_XmallocAlign = f; }

using initKanjiSysFn = void (*)();                           // 0x1e2351
inline initKanjiSysFn s_initKanjiSys = nullptr;
inline void bindInitKanjiSys(initKanjiSysFn f) { s_initKanjiSys = f; }

using ttStartTaskFn = void (*)(int, void*, int, int, int);   // 0x198d88
inline ttStartTaskFn s_ttStartTask = nullptr;
inline void bindttStartTask(ttStartTaskFn f) { s_ttStartTask = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t*   p_kanjiSys    = nullptr;  // 0x6d6548 (kanjiSys block =
                                            //   permanentword_txm; >= 0x14c B)
inline uint8_t*   p_tempwordTxm = nullptr;  // 0x5c8998 (tempword_txm; >= 0x50 B)
inline uint32_t*  p_zbufPsm     = nullptr;  // 0x6c834c
inline void*      p_prockanjiTask = nullptr;  // the __prockanji entry (0x1e1b11)

}  // namespace init_kanji_detail

// ── initKanji (0x1e1cd1) — the byte-exact port ──────────────────────────────
// One parameter: the glyph-slot pool size (the original's r0). The operations
// are in the ORIGINAL's address order.
inline void impl_initKanji(int slotCount) {
    namespace ik = init_kanji_detail;

    const uint8_t* K8 = ik::p_kanjiSys;      // 0x6d6548
    uint8_t* K = const_cast<uint8_t*>(K8);
    uint8_t* T = ik::p_tempwordTxm;          // 0x5c8998

    // 001e1cdc/0x1e1ce2: WinOpen(0x16) -> win
    void* win = ik::s_WinOpen ? ik::s_WinOpen(0x16) : nullptr;

    // 001e1ce8: str r0,[r8,#0x58] — kanjiSys+0x58 = win
    if (K) *reinterpret_cast<uint32_t*>(K + 0x58) = ik::asU32(win);

    // 001e1ce6/0x1e1cec: WinSetClearType(win, 2)
    if (ik::s_WinSetClearType) ik::s_WinSetClearType(win, 2);

    // 001e1cf0..0x1e1cf8: WinSetTEST(win, 0x30000)
    if (ik::s_WinSetTEST) ik::s_WinSetTEST(win, 0x30000);

    // 001e1cfc..0x1e1d16: WinSetZBUF(win, (ZBUF_PSM << 24) | 0x8c)
    {
        const uint32_t zpsm = ik::p_zbufPsm ? *ik::p_zbufPsm : 0;
        const uint32_t zbuf = (zpsm << 24) | 0x8c;
        if (ik::s_WinSetZBUF) ik::s_WinSetZBUF(win, zbuf);
    }

    // 001e1d1a..0x1e1d26: local txm slot = CdBuffLoadFile(6, 0, "2 kanjibase")
    void* txm = ik::s_CdBuffLoadFile ? ik::s_CdBuffLoadFile(6, 0, "2 kanjibase") : nullptr;

    // 001e1d2a..0x1e1d38: pack = CdBuffLoadFile(7, 0, "2 kanjipack")
    void* pack = ik::s_CdBuffLoadFile ? ik::s_CdBuffLoadFile(7, 0, "2 kanjipack") : nullptr;

    // 001e1d3e: CdSyncRead()
    if (ik::s_CdSyncRead) ik::s_CdSyncRead();

    // 001e1d44: str r4,[r8,#0x5c] — kanjiSys+0x5c = pack
    if (K) *reinterpret_cast<uint32_t*>(K + 0x5c) = ik::asU32(pack);

    // 001e1d42/0x1e1d48: tag = DatGetTag(pack)
    // Hardening (see above): the original never sees a null pack (the CD
    // loader always posts a buffer), but the clean-room cdSyncLoad returns
    // null when the data file is missing — and DatGetTag is a pure
    // pack+2, so a null pack would yield tag=0x8 (non-null garbage) and
    // the tag stores below would dereference it (SEGV). Gate on pack.
    const uint32_t* tag = ik::s_DatGetTag && pack ? ik::s_DatGetTag(pack) : nullptr;

    // 001e1d5e/0x1e1d6a/0x1e1d74/0x1e1d7c: the four tag stores (disasm order:
    // +0x64 = tag[2], +0x68 = tag[4], +0x60 = tag[0], +0x6c = tag[6])
    if (K && tag) {
        *reinterpret_cast<uint32_t*>(K + 0x64) = tag[2];
        *reinterpret_cast<uint32_t*>(K + 0x68) = tag[4];
        *reinterpret_cast<uint32_t*>(K + 0x60) = tag[0];
        *reinterpret_cast<uint32_t*>(K + 0x6c) = tag[6];
    }

    // 001e1d54/0x1e1d5a/0x1e1d5a/0x1e1d6e/0x1e1d80:
    // TxmAddTransPacket(win, txm, (short)(txm+6), (short)(txm+0xe), 0)
    if (ik::s_TxmAddTransPacket && txm) {
        const uint8_t* t = static_cast<const uint8_t*>(txm);
        const int texID0 = *reinterpret_cast<const int16_t*>(t + 0x06);
        const int texID1 = *reinterpret_cast<const int16_t*>(t + 0x0e);
        ik::s_TxmAddTransPacket(win, txm, texID0, texID1, 0);
    }

    // 001e1d84/0x1e1d88: WinAddTexFlushF(win)
    if (ik::s_WinAddTexFlushF) ik::s_WinAddTexFlushF(win);

    // 001e1d8c/0x1e1d8e: ttDelayTask(1)
    if (ik::s_ttDelayTask) ik::s_ttDelayTask(1);

    // 001e1d94..0x1e1d9c: the 16-byte TXM head copy (txm[0..3] -> 0x6d6548,
    // writeback dest -> 0x6d6558). A verbatim 4-word copy.
    if (K && txm) {
        const uint32_t* src = static_cast<const uint32_t*>(txm);
        uint32_t* dst = reinterpret_cast<uint32_t*>(K + 0x00);
        for (int i = 0; i < 4; i++) dst[i] = src[i];
    }

    // 001e1da2..0x1e1db4: tempword_txm+0x08..+0x0f = txm[8..0xf] (the 2nd
    // TXM-head half: byte, byte, u16, u16, u16). The first 8 bytes are NOT
    // written (they retain prior values).
    if (T && txm) {
        const uint8_t* t = static_cast<const uint8_t*>(txm);
        T[0x09] = t[9];
        T[0x08] = t[8];
        *reinterpret_cast<uint16_t*>(T + 0x0a) = *reinterpret_cast<const uint16_t*>(t + 0x0a);
        *reinterpret_cast<uint16_t*>(T + 0x0c) = *reinterpret_cast<const uint16_t*>(t + 0x0c);
        *reinterpret_cast<uint16_t*>(T + 0x0e) = *reinterpret_cast<const uint16_t*>(t + 0x0e);
    }

    // 001e1db6..0x1e1dda: CLUT loop 1 — TxmGetClutAddress(txm), copy 64 bytes
    // (4 x 16B) from clut to 0x6d6558 (permanentword_txm + 0x10).
    if (K && txm) {
        const uint32_t* clut = ik::s_TxmGetClutAddress ? ik::s_TxmGetClutAddress(txm) : nullptr;
        if (clut) {
            uint32_t* dst = reinterpret_cast<uint32_t*>(K + 0x10);
            for (int i = 0; i < 16; i++) dst[i] = clut[i];
        }
    }

    // 001e1ddc..0x1e1e02: CLUT loop 2 — TxmGetClutAddress(txm) AGAIN, copy 64
    // bytes from clut to 0x5c89a8 (tempword_txm + 0x10).
    if (T && txm) {
        const uint32_t* clut = ik::s_TxmGetClutAddress ? ik::s_TxmGetClutAddress(txm) : nullptr;
        if (clut) {
            uint32_t* dst = reinterpret_cast<uint32_t*>(T + 0x10);
            for (int i = 0; i < 16; i++) dst[i] = clut[i];
        }
    }

    // 001e1e04..0x1e1e14: CreateALTexture(&permanentword_txm, 0, 0)
    // (permanentword_txm base = the kanjiSys base 0x6d6548 = K)
    if (ik::s_CreateALTexture && K) ik::s_CreateALTexture(K, 0, 0);

    // 001e1e1a..0x1e1e24: CreateALTexture(&tempword_txm, 0, 0)
    if (ik::s_CreateALTexture && T) ik::s_CreateALTexture(T, 0, 0);

    // 001e1e34/0x1e1e3a: width0 = (short)(txm+2); height0 = (short)(txm+4)
    int width0 = 0, height0 = 0;
    if (txm) {
        const uint8_t* t = static_cast<const uint8_t*>(txm);
        width0 = *reinterpret_cast<const int16_t*>(t + 0x02);
        height0 = *reinterpret_cast<const int16_t*>(t + 0x04);
    }

    // 001e1e3e: image = TxmGetImageAddress(txm)
    void* image = ik::s_TxmGetImageAddress ? ik::s_TxmGetImageAddress(txm) : nullptr;

    // 001e1e44/0x1e1e46: altx = GetALTexture(&permanentword_txm)
    void* altx = ik::s_GetALTexture && K ? ik::s_GetALTexture(K) : nullptr;

    // 001e1e4a..0x1e1e6c: FontTransImage(win, 0, 0, width0, height0, 0x100,
    // 0x3f00, image, altx)
    if (ik::s_FontTransImage) {
        ik::s_FontTransImage(win, 0, 0, width0, height0, 0x100, 0x3f00, image, altx);
    }

    // 001e1e70/0x1e1e72: XfreeN(&txm) — frees the kanjibase handle, nulls it
    if (ik::s_XfreeN) ik::s_XfreeN(&txm);

    // 001e1e60: n = slotCount * 5 * 16 = slotCount * 0x50
    const uint32_t n = static_cast<uint32_t>(slotCount) * 0x50;

    // 001e1e76..0x1e1e82: s = XmallocAlign(n, "2 kanjiman", 0x10)
    // Route through the seam: production binds the MAP_32BIT low-4GB wrapper
    // (seam_mirrors.h; the 32-bit kanjiSys pointer stores must not truncate);
    // lock tests bind the fake pool. Unbound fallback: direct MAP_32BIT mmap.
    void* s = ik::s_XmallocAlign ? ik::s_XmallocAlign(n, "2 kanjiman", 0x10)
                                 : ik::kanjiPoolAlloc(n);

    if (s != nullptr) {
        uint8_t* pool = static_cast<uint8_t*>(s);

        // 001e1e90: kanjiSys+0x88 = s (kmBuff_search)
        // 001e1e94: kanjiSys+0x50 = s (kmBuff)
        // 001e1e96: kanjiSys+0x54 = s+n (kmBuff_end)
        if (K) {
            *reinterpret_cast<uint32_t*>(K + 0x88) = ik::asU32(s);
            *reinterpret_cast<uint32_t*>(K + 0x50) = ik::asU32(s);
            *reinterpret_cast<uint32_t*>(K + 0x54) = ik::asU32(pool + n);
        }

        // 001e1e98: memset(s, 0, n)
        std::memset(pool, 0, n);

        // 001e1e9c/0x1e1e9e: if (n != 0) the slot loop (slotCount iterations)
        if (n != 0) {
            for (uint32_t k = 0; k < static_cast<uint32_t>(slotCount); k++) {
                uint8_t* slot = pool + k * 0x50;
                // 001e1eb8: slot+0x04 = index (u16)
                *reinterpret_cast<uint16_t*>(slot + 0x04) =
                    static_cast<uint16_t>(k);
                // 001e1ebe: slot+0x06 = 0xffff (u16)
                *reinterpret_cast<uint16_t*>(slot + 0x06) = 0xffff;
                // 001e1ec4: slot+0x0c = 0 (u32)
                *reinterpret_cast<uint32_t*>(slot + 0x0c) = 0;
            }
        }
    }

    // 001e1ed0..0x1e1ed4: memset(tempwordChk, 0, 0xd2)  (0x6d65d8 = K+0x90)
    if (K) std::memset(K + 0x90, 0, 0xd2);

    // 001e1ed8: initKanjiOffsetTable() (= initKanjiSys)
    if (ik::s_initKanjiSys) ik::s_initKanjiSys();

    // 001e1edc..0x1e1ef0: ttStartTask(0x2d, __prockanji, 0, 0x2000, 0x85)
    if (ik::s_ttStartTask) {
        ik::s_ttStartTask(0x2d, ik::p_prockanjiTask, 0, 0x2000, 0x85);
    }

    // (2026-11-03, the glyph round) The boot observability: the atlas-ready
    // word (kanjiSys+0x60 = tag[0], the entryKanji gate) + the slot pool.
    std::printf("[kanji] atlas ready=%d pool=%p\n",
                K ? static_cast<int>(
                        *reinterpret_cast<const uint32_t*>(K + 0x60) != 0)
                  : 0,
                K ? reinterpret_cast<const void*>(static_cast<uintptr_t>(
                        *reinterpret_cast<const uint32_t*>(K + 0x50)))
                  : nullptr);
}

}  // namespace dgf
