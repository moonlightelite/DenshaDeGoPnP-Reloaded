// src/graphics/init_score.h — the byte-exact port of initScore (0x1d6309),
// the one-time setup of the score HUD sprites: it cancels the score attach
// group (&0x6d4d94), its slowdown move (&0x6d4d98) and the 10 live score
// sprite slots (0x6d4d9c..0x6d4dc8, cancelSprite on each non-null slot
// WORD ADDRESS), re-stamps the score table (score = 1, the 0xb limit, the
// three zero words), re-claims a fresh attach group —
// entrySprAttachID(-1, 0x26c, 6, 0xb) — plus a slowdown move over the
// attach object's +0/+4 words (factor 0.2f), seeds the local _regsprite
// (0x5be358: w0 = 0, w1 = 0x41), then builds 11 sprites: six from txm id
// 0x2c (slot k gets +0x28 = getRand(10) << 5, +0x20 = 0x20, attach (k,
// 0x23*k, 0)), one from txm id 0x29 (slot 6, attach (6, 0xca, 0x1e)), one
// from txm id 0x2a (slot 7, +0x28 = 0xf0, +0x20 = 0x18, attach (7, 0xb8,
// 8)) and three more from txm id 0x2a (slots 8..10, +0x28 = 0xc0,
// +0x20 = 0x18, attach (k, 0xea - 0x10*(k-8), 8)).
//
// Source of truth: Ghidra program `dgf` — initScore @ 0x1d6309 (Thumb; the
// disassembly lists the entry at 0x1d6308, 149 instructions, body to
// 0x1d64ae, the literal pool at 0x1d64b0). Raw disassembly (GROUND TRUTH)
// verified instruction-by-instruction:
//
// 001d6308: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
// 001d630c: sub sp, #0x14
// 001d630e: ldr r4, [0x001d64b4]      │ r4 = *(0x1d64b4) = 0x6d4d9c (the
//                                     │  slot-array base; VERIFIED pool word)
// 001d6310: sub.w r0, r4, #0x8        │ r0 = 0x6d4d94 (& the attach slot)
// 001d6314: add.w r5, r4, #0x2c       │ r5 = 0x6d4dc8 (the loop end)
// 001d6318: bl 0x0020d914             │ cancelSprAttach(&0x6d4d94)
// 001d631c: subs r0, r4, #0x4         │ r0 = 0x6d4d98 (& the move slot)
// 001d631e: bl 0x0020db1c             │ cancelSprMove(&0x6d4d98)
// 001d6322: ldr r3, [r4,#0x0]         │ r3 = *slot (r4 = the slot address)
// 001d6324: mov r0, r4
// 001d6326: adds r4, #0x4             │ slot += 4
// 001d6328: cbz r3, 0x001d632e        │ *slot == 0 -> skip
// 001d632a: bl 0x001b15cc             │ cancelSprite(slot ADDRESS)
// 001d632e: cmp r4, r5                │ slot == 0x6d4dc8? (10 slots)
// 001d6330: bne 0x001d6322
// 001d6332: movs r4, #0xb             │ r4 = 0xb
// 001d6334: movw r5, #0x4d70  ┐
// 001d6338: movt r5, #0x6d    │ r5 = 0x6d4d70 (score table base)
// 001d633c: movs r6, #0x0        │ r6 = 0
// 001d633e: mov r3, r4           │ r3 = 0xb (arg4 of entrySprAttachID)
// 001d6340: movs r7, #0x1        │ r7 = 1
// 001d6342: mov.w r1, #0x26c     │ r1 = 0x26c
// 001d6346: movs r2, #0x6        │ r2 = 6
// 001d6348: mov.w r0, #0xffffffff │ r0 = -1
// 001d634c: str r7, [r5,#0x0]   │ 0x6d4d70 = 1   (score)
// 001d634e: str r4, [r5,#0x58]  │ 0x6d4dc8 = 0xb (the limit word)
// 001d6350: movw r10, #0x4b94   ┐
// 001d6354: str r6, [r5,#0x4]   │ 0x6d4d74 = 0
// 001d6356: mov r7, r6          │ r7 = 0 (the j accumulator)
// 001d6358: str r6, [r5,#0x8]   │ 0x6d4d78 = 0
// 001d635a: add.w r9, r5, #0x2c │ r9 = 0x6d4d9c (slot array)
// 001d635e: str r6, [r5,#0x18]  │ 0x6d4d88 = 0
// 001d6360: mov r4, r6          │ r4 = 0 (loop i)
// 001d6362: bl 0x0020d89c       │ r0 = entrySprAttachID(-1, 0x26c, 6, 0xb)
// 001d6366: mov r1, r0          │ r1 = attach
// 001d6368: ldr r2, [r0,#0x0]   │ r2 = *(attach + 0)   (READ)
// 001d636a: ldr.w r3, [r1,#0x4]!│ r3 = *(attach + 4) (READ); r1 = attach+4
// 001d636e: movt r10, #0x6d     │ r10 = 0x6d4b94 (the gamespman object)
// 001d6372: vldr.32 s0, [pc,#0x144] │ s0 = *(0x1d64b8) = 0x3e4ccccd = 0.2f
// 001d6376: str r0, [r5,#0x24]  │ 0x6d4d94 = attach
// 001d6378: bl 0x0020da18       │ r0 = entrySprMoveSlowdown(attach,
//                                │  attach+4, *(attach+0), *(attach+4), 0.2f)
// 001d637c: movw r3, #0xe358  ┐
// 001d6380: movs r2, #0x41    │ r3 = 0x5be358 (& the local _regsprite)
// 001d6382: movt r3, #0x5b    │
// 001d6386: str r0, [r5,#0x28]│ 0x6d4d98 = move
// 001d6388: str r6, [r3,#0x0] │ 0x5be358 = 0  (initScore()::sp w0)
// 001d638a: str r2, [r3,#0x4] │ 0x5be35c = 0x41 (initScore()::sp w1)
// ── loop 1: i = 0..5, txm id 0x2c ──────────────────────────────────────────
// 001d638c: movs r1, #0x2c
// 001d638e: ldr.w r0, [r10,#0x4] │ r0 = *(0x6d4b98) (the gamespman+4 word)
// 001d6392: bl 0x00213ffc        │ head = getTxmDatHead(r0, 0x2c)
// 001d6396: movw r2, #0xe358  ┐
// 001d639a: mov r1, r0         │ r1 = head
// 001d639c: movt r2, #0x5b    │ r2 = 0x5be358 (& _regsprite)
// 001d63a0: movs r0, #0x0
// 001d63a2: bl 0x001b15f8        │ sp = entryFastSprite(0, head, &regsp)
// 001d63a6: mov r11, r0        │ r11 = sp (the register value)
// 001d63a8: movs r0, #0xa      │ r0 = 10
// 001d63aa: str.w r11, [r9,#0x0]│ slot[i] = sp (r9 = 0x6d4d9c + 4*i)
// 001d63ae: movw r8, #0x4b94  ┐
// 001d63b2: bl 0x001b1c94      │ rv = getRand(10)
// 001d63b6: ldr.w r2, [r9],#0x4│ r2 = slot[i] RE-READ; r9 += 4
// 001d63ba: lsls r1, r0, #0x5  │ r1 = rv << 5
// 001d63bc: mov.w lr, #0x20    │ lr = 0x20
// 001d63c0: ldr r0, [r5,#0x24] │ r0 = 0x6d4d94 RE-READ (the attach)
// 001d63c2: movs r3, #0x0      │ r3 = 0 (spilled as the 5th arg below)
// 001d63c4: str.w r1, [r11,#0x28]│ sp+0x28 = rv << 5 (the r11 REGISTER)
// 001d63c8: mov r1, r4         │ r1 = i
// 001d63ca: str.w lr, [r2,#0x20] │ r2+0x20 = 0x20 (the RE-READ slot value)
// 001d63ce: adds r4, #0x1      │ i++
// 001d63d0: str r3, [sp,#0x0]   │ stack[0] = 0 (the 5th setSprAttach arg)
// 001d63d2: mov r3, r7         │ r3 = j
// 001d63d4: movw r6, #0x4d70  ┐
// 001d63d8: bl 0x0020d920      │ setSprAttach(attach, i, sp, j, 0)
// 001d63dc: cmp r4, #0x6       │ i == 6?
// 001d63de: add.w r7, r7, #0x23│ j += 0x23 (j = 0, 0x23, 0x46, 0x69, 0x8c,
//                                │  0xaf for i = 0..5)
// 001d63e2: movt r8, #0x6d     │ r8 = 0x6d4b94
// 001d63e6: movt r6, #0x6d
// 001d63ea: bne 0x001d638c
// ── slot 6: txm id 0x29 ────────────────────────────────────────────────────
// 001d63ec: ldr.w r0, [r8,#0x4] │ r0 = *(0x6d4b98)
// 001d63f0: movs r1, #0x29
// 001d63f2: bl 0x00213ffc        │ head = getTxmDatHead(r0, 0x29)
// 001d63f6: movw r2, #0xe358  ┐
// 001d63fa: mov.w r12, #0x8    │ r12 = 8 (loop-2 start index, spilled)
// 001d63fe: mov r1, r0
// 001d6400: movt r2, #0x5b    │ r2 = &regsp
// 001d6404: movs r0, #0x0
// 001d6406: str.w r12, [sp,#0x8]│ spill r12
// 001d640a: bl 0x001b15f8        │ sp6 = entryFastSprite(0, head, &regsp)
// 001d640e: movs r3, #0x1e     │ r3 = 0x1e (5th arg)
// 001d6410: mov r7, r0         │ r7 = sp6
// 001d6412: mov r2, r7
// 001d6414: mov r1, r4         │ r1 = 6 (r4 = 6 after loop 1)
// 001d6416: ldr r0, [r6,#0x24] │ r0 = attach RE-READ (0x6d4d94)
// 001d6418: movs r4, #0xea     │ r4 = 0xea (loop-2 j start)
// 001d641a: str r3, [sp,#0x0]   │ stack[0] = 0x1e
// 001d641c: movs r3, #0xca     │ r3 = 0xca (4th arg)
// 001d641e: str r7, [r6,#0x44] │ 0x6d4db4 = sp6 (slot[6]; BEFORE the call)
// 001d6420: movs r7, #0xc0     │ r7 = 0xc0 (loop-2 +0x28 value)
// 001d6422: bl 0x0020d920       │ setSprAttach(attach, 6, sp6, 0xca, 0x1e)
// ── slot 7: txm id 0x2a ────────────────────────────────────────────────────
// 001d6426: ldr.w r0, [r8,#0x4] │ r0 = *(0x6d4b98)
// 001d642a: movs r1, #0x2a
// 001d642c: bl 0x00213ffc        │ head = getTxmDatHead(r0, 0x2a)
// 001d6430: movw r2, #0xe358  ┐
// 001d6434: mov r1, r0
// 001d6436: movs r3, #0x18     │ r3 = 0x18 (spilled, reloaded at 0x1d644a)
// 001d6438: movt r2, #0x5b    │ r2 = &regsp
// 001d643c: movs r0, #0x0
// 001d643e: str r3, [sp,#0xc]   │ spill 0x18
// 001d6440: bl 0x001b15f8        │ sp7 = entryFastSprite(0, head, &regsp)
// 001d6444: ldr.w r12, [sp,#0x8] │ r12 = 8 (reload)
// 001d6448: mov r2, r0         │ r2 = sp7
// 001d644a: ldr r3, [sp,#0xc]   │ r3 = 0x18 (reload)
// 001d644c: movs r1, #0xf0     │ r1 = 0xf0
// 001d644e: str r2, [r6,#0x48] │ 0x6d4db8 = sp7 (slot[7])
// 001d6450: ldr r0, [r6,#0x24] │ r0 = attach RE-READ
// 001d6452: mov r9, r12         │ r9 = 8 (loop-2 index)
// 001d6454: str r1, [r2,#0x28] │ sp7+0x28 = 0xf0
// 001d6456: mov r11, r3         │ r11 = 0x18
// 001d6458: str r3, [r2,#0x20] │ sp7+0x20 = 0x18
// 001d645a: movs r1, #0x7      │ r1 = 7
// 001d645c: str.w r12, [sp,#0x0]│ stack[0] = 8 (5th arg)
// 001d6460: movs r3, #0xb8     │ r3 = 0xb8 (4th arg)
// 001d6462: mov r8, r12         │ r8 = 8 (the slot-store index)
// 001d6464: bl 0x0020d920        │ setSprAttach(attach, 7, sp7, 0xb8, 8)
// ── loop 2: i = 8..0xa, txm id 0x2a ────────────────────────────────────────
// 001d6468: movs r1, #0x2a
// 001d646a: ldr.w r0, [r10,#0x4] │ r0 = *(0x6d4b98) (RE-READ each iteration)
// 001d646e: bl 0x00213ffc        │ head = getTxmDatHead(r0, 0x2a)
// 001d6472: movw r2, #0xe358  ┐
// 001d6476: mov r1, r0
// 001d6478: movt r2, #0x5b     │ r2 = &regsp
// 001d647c: movs r0, #0x0
// 001d647e: bl 0x001b15f8        │ sp = entryFastSprite(0, head, &regsp)
// 001d6482: add.w r3, r5, r9, lsl #0x2 │ r3 = 0x6d4d70 + i*4 (r5 = 0x6d4d70)
// 001d6486: mov r2, r0          │ r2 = sp
// 001d6488: mov r1, r9          │ r1 = i (READ BEFORE the increment)
// 001d648a: str r0, [r3,#0x2c] │ slot[i] = sp (0x6d4d9c + 4*i)
// 001d648c: add.w r9, r9, #0x1   │ i++
// 001d6490: ldr r6, [r5,#0x24]   │ r6 = attach RE-READ (0x6d4d94)
// 001d6492: mov r3, r4          │ r3 = j (0xea, 0xda, 0xca)
// 001d6494: str r7, [r0,#0x28]  │ sp+0x28 = 0xc0 (r7)
// 001d6496: subs r4, #0x10      │ j -= 0x10
// 001d6498: str.w r11, [r0,#0x20]│ sp+0x20 = 0x18 (r11)
// 001d649c: mov r0, r6
// 001d649e: str.w r8, [sp,#0x0]  │ stack[0] = 8 (5th arg)
// 001d64a2: bl 0x0020d920         │ setSprAttach(attach, i, sp, j, 8)
// 001d64a6: cmp.w r9, #0xb       │ i == 0xb?
// 001d64aa: bne 0x001d6468
// 001d64ac: add sp, #0x14
// 001d64ae: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Decompiler output (control flow identical; the "+0x58" limit word and the
// slot[6]/slot[7] stores render as DAT_006d4dc8 / DAT_006d4db4 / DAT_006d4db8
// — the same words as the slot-array words +0x58 / +0x44 / +0x48):
//
//   void initScore(void) {
//     cancelSprAttach(&DAT_006d4d94);
//     cancelSprMove((_sprmove **)&DAT_006d4d98);
//     for (void** pp = &DAT_006d4d9c; pp != &DAT_006d4dc8; pp++)
//       if (*pp) cancelSprite(pp);
//     score = 1;                 // 0x6d4d70
//     DAT_006d4dc8 = 0xb;
//     DAT_006d4d74 = 0;  DAT_006d4d78 = 0;  DAT_006d4d88 = 0;
//     DAT_006d4d94 = entrySprAttachID(-1, 0x26c, 6, 0xb);
//     DAT_006d4d98 = entrySprMoveSlowdown(DAT_006d4d94, DAT_006d4d94+4,
//                                         *DAT_006d4d94, *(DAT_006d4d94+4), 0.2f);
//     initScore()::sp = 0;       // 0x5be358
//     DAT_005be35c = 0x41;
//     int j = 0;
//     for (int i = 0; i != 6; i++) {
//       void* sp = entryFastSprite(0, getTxmDatHead(*(0x6d4b98), 0x2c),
//                                  &initScore()::sp);
//       (&DAT_006d4d9c)[i] = sp;
//       sp[0x28/4] = getRand(10) << 5;
//       (&DAT_006d4d9c)[i][0x20/4] = 0x20;   // the RE-READ slot word
//       setSprAttach(DAT_006d4d94, i, sp, j, 0);
//       j += 0x23;
//     }
//     void* sp6 = entryFastSprite(0, getTxmDatHead(*(0x6d4b98), 0x29), ...);
//     DAT_006d4db4 = sp6;  setSprAttach(DAT_006d4d94, 6, sp6, 0xca, 0x1e);
//     void* sp7 = entryFastSprite(0, getTxmDatHead(*(0x6d4b98), 0x2a), ...);
//     DAT_006d4db8 = sp7;  sp7[0x28/4] = 0xf0;  sp7[0x20/4] = 0x18;
//     setSprAttach(DAT_006d4d94, 7, sp7, 0xb8, 8);
//     int k = 0xea;
//     for (int i = 8; i != 0xb; i++) {
//       void* sp = entryFastSprite(0, getTxmDatHead(*(0x6d4b98), 0x2a), ...);
//       (&DAT_006d4d9c)[i] = sp;
//       sp[0x28/4] = 0xc0;  sp[0x20/4] = 0x18;
//       setSprAttach(DAT_006d4d94, i, sp, k, 8);
//       k -= 0x10;
//     }
//   }
//
// ── Process-global layout (32-bit ARM, verified) ───────────────────────────
//   0x6d4d70  score table (the word array; 0x5c bytes touched here):
//     +0x00 (0x6d4d70) score     — store 1
//     +0x04 (0x6d4d74)           — store 0
//     +0x08 (0x6d4d78)           — store 0
//     +0x18 (0x6d4d88)           — store 0
//     +0x24 (0x6d4d94) attach    — store entrySprAttachID()
//     +0x28 (0x6d4d98) move      — store entrySprMoveSlowdown()
//     +0x2c..+0x54 (0x6d4d9c..0x6d4dc4) slots[10] — the sprite records
//     +0x58 (0x6d4dc8) limit     — store 0xb
//   0x6d4b94  gamespman object (20 bytes; 0x6d4b98 = +4 = spManTxmBig per
//             game_loop.h) — READ: the word at +4 (0x6d4b98) is the txm
//             package of getTxmDatHead, re-read before EVERY getTxmDatHead
//             call (11 reads).
//   0x5be358  initScore()::sp (the local _regsprite) — w0 (0x5be358) store
//             0, w1 (0x5be35c) store 0x41; its ADDRESS is the 3rd arg of
//             every entryFastSprite call.
//   0x1d64b4  literal pool word = 0x6d4d9c (the slot base r4; VERIFIED).
//   0x1d64b8  literal pool float = 0x3e4ccccd = 0.2f (VERIFIED; the vldr
//             EA = 0x1d6372 + 0x144 + 2 = 0x1d64b8).
//
// ── Callee side-effects (verified against native_ports.h stub shapes) ──────
//   cancelSprAttach @ 0x20d914:  void(_sprattach**) — arg &0x6d4d94.
//   cancelSprMove @ 0x20db1c:    void(_sprmove**) — arg &0x6d4d98.
//   cancelSprite @ 0x1b15cc:     void(_spmanage**) — arg the slot ADDRESS
//     (10 iterations; only non-null slots call).
//   entrySprAttachID @ 0x20d89c: _sprattach*(int, int, int, int) —
//     (-1, 0x26c, 6, 0xb); the result is stored to 0x6d4d94.
//   entrySprMoveSlowdown @ 0x20da18: _sprmove*(int*, int*, int, int, float) —
//     (attach, attach+4, *(attach+0), *(attach+4), 0.2f); the +0/+4 words
//     are READ before the attach store at 0x6d4d94; result to 0x6d4d98.
//   getTxmDatHead @ 0x213ffc:    TXM_HEAD*(void* dat, int id) — dat =
//     *(0x6d4b98), id in {0x2c x6, 0x29 x1, 0x2a x4}; 11 calls.
//   entryFastSprite @ 0x1b15f8:  _spmanage*(H_WIN*, TXM_HEAD*, _regsprite*)
//     — (0, head, &0x5be358); 11 calls.
//   getRand @ 0x1b1c94:          int(int) — (10); 6 calls (loop 1 only).
//   setSprAttach @ 0x20d920:     void(_sprattach*, int, _spmanage*, int, int)
//     — the 5th arg is the STACK arg (sp[0]); the attach is RE-READ from
//     0x6d4d94 before every call (11 calls).
//
// ── Porting conventions (matching auto_run_init.h / cursor2_move.h) ────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    sequence of operations and their arguments, in the original's address
//    order (including the attach re-reads, the slot re-read in loop 1 and
//    the txm-word re-reads).
//  * The 9 callees are SEAMS: file-static inline function pointers. An
//    unbound seam is skipped (return null/0); the original always calls.
//    The host binds them to the native_ports.h targets; the test binds
//    recording fixtures.
//  * The three process-globals (the 0x6d4d70 score table, the 0x6d4b98
//    txm word, the 0x5be358 _regsprite) are SEAMS: file-static inline slot
//    pointers. The score table is a 32-bit word array (the original's
//    pointer words are 32-bit — the host mirror keeps the stored addresses
//    in their low 32 bits, the cursor2_move.h convention). A null table
//    returns at the gate; a null txm word reads 0; a null _regsprite skips
//    its two stores (hardening, not in the original — the original always
//    dereferences).
//
// ── UNBOUND in the host (not live) ─────────────────────────────────────────
//  The stub dgf::initScore() in native_ports.h:7662 stays no-op; at
//  integration a forwarder calls impl_initScore as-is (the signatures
//  match: both void(), no args) and binds the seams (the native_ports.h
//  cancelSprAttach/cancelSprMove/cancelSprite/entrySprAttachID/
//  entrySprMoveSlowdown/getTxmDatHead/entryFastSprite/getRand/setSprAttach,
//  a 32-bit score-table mirror for 0x6d4d70, the gamespman+4 word for
//  0x6d4b98 and a _regsprite mirror for 0x5be358). Until then the
//  byte-exact test (tests/init_score_test.cpp) is the only consumer.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace init_score_detail {

// ── Function seams (original addresses, exact call shapes) ─────────────────
using CancelSprAttachFn = void (*)(void**);          // 0x20d914
inline CancelSprAttachFn s_cancelSprAttach = nullptr;
inline void bindCancelSprAttach(CancelSprAttachFn f) { s_cancelSprAttach = f; }

using CancelSprMoveFn = void (*)(void**);            // 0x20db1c
inline CancelSprMoveFn s_cancelSprMove = nullptr;
inline void bindCancelSprMove(CancelSprMoveFn f) { s_cancelSprMove = f; }

using CancelSpriteFn = void (*)(void**);             // 0x1b15cc
inline CancelSpriteFn s_cancelSprite = nullptr;
inline void bindCancelSprite(CancelSpriteFn f) { s_cancelSprite = f; }

using EntrySprAttachIdFn = void* (*)(int, int, int, int);  // 0x20d89c
inline EntrySprAttachIdFn s_entrySprAttachId = nullptr;
inline void bindEntrySprAttachId(EntrySprAttachIdFn f) { s_entrySprAttachId = f; }

using EntrySprMoveSlowdownFn = void* (*)(void*, void*, int, int, float);  // 0x20da18
inline EntrySprMoveSlowdownFn s_entrySprMoveSlowdown = nullptr;
inline void bindEntrySprMoveSlowdown(EntrySprMoveSlowdownFn f) {
    s_entrySprMoveSlowdown = f;
}

using GetTxmDatHeadFn = void* (*)(void* dat, int id); // 0x213ffc
inline GetTxmDatHeadFn s_getTxmDatHead = nullptr;
inline void bindGetTxmDatHead(GetTxmDatHeadFn f) { s_getTxmDatHead = f; }

using EntryFastSpriteFn = void* (*)(void* hwin, void* head, void* regsp);  // 0x1b15f8
inline EntryFastSpriteFn s_entryFastSprite = nullptr;
inline void bindEntryFastSprite(EntryFastSpriteFn f) { s_entryFastSprite = f; }

using GetRandFn = int (*)(int);                      // 0x1b1c94
inline GetRandFn s_getRand = nullptr;
inline void bindGetRand(GetRandFn f) { s_getRand = f; }

using SetSprAttachFn = void (*)(void* attach, int slot, void* sp, int a, int b);  // 0x20d920
inline SetSprAttachFn s_setSprAttach = nullptr;
inline void bindSetSprAttach(SetSprAttachFn f) { s_setSprAttach = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses) ───────────
inline uint32_t* p_scoreTable = nullptr;  // 0x6d4d70 (the score table words;
                                          //   +0x00 score, +0x04, +0x08,
                                          //   +0x18, +0x24 attach, +0x28
                                          //   move, +0x2c..+0x54 slots[10],
                                          //   +0x58 limit)
inline uint32_t* p_scoreTxm = nullptr;    // 0x6d4b98 (the gamespman+4 word;
                                          //   getTxmDatHead's dat arg)
inline uint32_t* p_scoreRegSprite = nullptr;  // 0x5be358 (initScore()::sp,
                                          //   the local _regsprite; w0/w1
                                          //   seeded, its address passed to
                                          //   entryFastSprite)

}  // namespace init_score_detail

// ── initScore (0x1d6309) — the byte-exact port ─────────────────────────────
// Signature matches the native_ports.h stub (void(), no args) so the future
// forwarder calls impl_initScore as-is.
inline void impl_initScore() {
    namespace is = init_score_detail;

    // 001d630e: ldr r4, [0x001d64b4] — r4 = 0x6d4d9c (the slot-array base).
    // The score table base is r4 - 0x2c. Hardening: a null table returns
    // (the original always has it).
    uint32_t* tbl = is::p_scoreTable;
    if (!tbl) return;

    // 001d6310/0x20d914: cancelSprAttach(&0x6d4d94) — the attach slot,
    // table word +0x24 (r4 - 8 = 0x6d4d94).
    if (is::s_cancelSprAttach)
        is::s_cancelSprAttach(reinterpret_cast<void**>(tbl + 0x24 / 4));
    // 001d631c/0x20db1c: cancelSprMove(&0x6d4d98) — the move slot, word +0x28.
    if (is::s_cancelSprMove)
        is::s_cancelSprMove(reinterpret_cast<void**>(tbl + 0x28 / 4));

    // 001d6322..0x1d6330: walk slots 0x6d4d9c..0x6d4dc8 (words +0x2c..+0x54,
    // 10 slots); cancelSprite on each non-null SLOT ADDRESS.
    for (int k = 0; k < 10; ++k) {
        uint32_t* slot = tbl + (0x2c / 4) + k;
        if (*slot && is::s_cancelSprite)
            is::s_cancelSprite(reinterpret_cast<void**>(slot));
    }

    // 001d634c..0x1d635e: the five table stores, in the original's order.
    tbl[0x00 / 4] = 1;       // 001d634c: score = 1
    tbl[0x58 / 4] = 0xb;     // 001d634e: the limit word
    tbl[0x04 / 4] = 0;       // 001d6354
    tbl[0x08 / 4] = 0;       // 001d6358
    tbl[0x18 / 4] = 0;       // 001d635e

    // 001d6362: attach = entrySprAttachID(-1, 0x26c, 6, 0xb).
    void* attach = nullptr;
    if (is::s_entrySprAttachId)
        attach = is::s_entrySprAttachId(-1, 0x26c, 6, 0xb);
    // 001d6368/0x1d636a: r2 = *(attach+0), r3 = *(attach+4) — READ before
    // the attach store (the post-increment ldr.w r3,[r1,#4]! sets r1 =
    // attach+4). Hardening: a null attach reads 0 (the original would
    // fault).
    int a0 = 0, a1 = 0;
    if (attach) {
        a0 = static_cast<int32_t>(*reinterpret_cast<uint32_t*>(attach));
        a1 = static_cast<int32_t>(
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(attach) + 4));
    }
    // 001d6376: 0x6d4d94 = attach.
    tbl[0x24 / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(attach));
    // 001d6378: move = entrySprMoveSlowdown(attach, attach+4, a0, a1, 0.2f).
    void* move = nullptr;
    if (attach && is::s_entrySprMoveSlowdown)
        move = is::s_entrySprMoveSlowdown(
            attach, reinterpret_cast<uint8_t*>(attach) + 4, a0, a1, 0.2f);
    // 001d6386: 0x6d4d98 = move.
    tbl[0x28 / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(move));

    // 001d6388/0x1d638a: the _regsprite seed (0x5be358: w0 = 0, w1 = 0x41).
    // Hardening: a null regsp skips the stores (the call arg below stays
    // null — the original always has it).
    uint32_t* regsp = is::p_scoreRegSprite;
    if (regsp) {
        regsp[0] = 0;
        regsp[1] = 0x41;
    }

    const uint32_t* txmP = is::p_scoreTxm;
    auto txmWord = [txmP]() -> void* {
        // 001d638e &c: ldr.w r0, [r10,#0x4] — *(0x6d4b98), RE-READ before
        // every getTxmDatHead (the value is stable; the read is the
        // original's).
        return txmP ? reinterpret_cast<void*>(*txmP) : nullptr;
    };

    // ── loop 1: i = 0..5, txm id 0x2c ─────────────────────────────────────
    for (int i = 0, j = 0; i != 6; ++i, j += 0x23) {
        // 001d638c-0x213ffc: head = getTxmDatHead(*(0x6d4b98), 0x2c).
        void* head = nullptr;
        if (is::s_getTxmDatHead)
            head = is::s_getTxmDatHead(txmWord(), 0x2c);
        // 001d6396-0x1b15f8: sp = entryFastSprite(0, head, &regsp).
        void* sp = nullptr;
        if (is::s_entryFastSprite)
            sp = is::s_entryFastSprite(nullptr, head,
                                       reinterpret_cast<void*>(regsp));
        // 001d63aa: slot[i] = sp (the store is unconditional — the
        // original stores r0 even when the seam is unbound/null).
        uint32_t* slot = tbl + (0x2c / 4) + i;
        *slot = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sp));
        // 001d63a8/0x1b1c94: rv = getRand(10).
        int rv = 0;
        if (is::s_getRand) rv = is::s_getRand(10);
        // 001d63ba: r1 = rv << 5.
        const uint32_t rshift = static_cast<uint32_t>(rv) << 5;
        // 001d63b6: ldr.w r2, [r9],#4 — the slot word RE-READ (sp).
        const uint32_t spWord = *slot;
        // 001d63c0: r0 = attach RE-READ from 0x6d4d94.
        void* attachReload = reinterpret_cast<void*>(tbl[0x24 / 4]);
        // 001d63c4: sp+0x28 = rv << 5 (the REGISTER value, not the reload).
        if (sp)
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(sp) + 0x28) = rshift;
        // 001d63ca: r2+0x20 = 0x20 (the RE-READ value).
        if (spWord)
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(
                    reinterpret_cast<void*>(spWord)) + 0x20) = 0x20;
        // 001d63d8: setSprAttach(attach, i, sp, j, 0) — the 5th arg is the
        // stack arg.
        if (is::s_setSprAttach)
            is::s_setSprAttach(attachReload, i, sp, j, 0);
    }

    // ── slot 6: txm id 0x29 ───────────────────────────────────────────────
    {
        void* head = nullptr;
        if (is::s_getTxmDatHead)
            head = is::s_getTxmDatHead(txmWord(), 0x29);
        void* sp6 = nullptr;
        if (is::s_entryFastSprite)
            sp6 = is::s_entryFastSprite(nullptr, head,
                                        reinterpret_cast<void*>(regsp));
        // 001d6416: attach RE-READ.
        void* attachReload = reinterpret_cast<void*>(tbl[0x24 / 4]);
        // 001d641e: 0x6d4db4 = sp6 (slot[6]) — BEFORE the setSprAttach call.
        tbl[0x44 / 4] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sp6));
        // 001d6422: setSprAttach(attach, 6, sp6, 0xca, 0x1e).
        if (is::s_setSprAttach)
            is::s_setSprAttach(attachReload, 6, sp6, 0xca, 0x1e);
    }

    // ── slot 7: txm id 0x2a ───────────────────────────────────────────────
    {
        void* head = nullptr;
        if (is::s_getTxmDatHead)
            head = is::s_getTxmDatHead(txmWord(), 0x2a);
        void* sp7 = nullptr;
        if (is::s_entryFastSprite)
            sp7 = is::s_entryFastSprite(nullptr, head,
                                        reinterpret_cast<void*>(regsp));
        // 001d6450: attach RE-READ.
        void* attachReload = reinterpret_cast<void*>(tbl[0x24 / 4]);
        // 001d644e: 0x6d4db8 = sp7 (slot[7]).
        tbl[0x48 / 4] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sp7));
        // 001d6454: sp7+0x28 = 0xf0.
        if (sp7)
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(sp7) + 0x28) = 0xf0;
        // 001d6458: sp7+0x20 = 0x18.
        if (sp7)
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(sp7) + 0x20) = 0x18;
        // 001d6464: setSprAttach(attach, 7, sp7, 0xb8, 8).
        if (is::s_setSprAttach)
            is::s_setSprAttach(attachReload, 7, sp7, 0xb8, 8);
    }

    // ── loop 2: i = 8..0xa, txm id 0x2a ───────────────────────────────────
    for (int i = 8, j = 0xea; i != 0xb; ++i, j -= 0x10) {
        // 001d6468-0x213ffc: head = getTxmDatHead(*(0x6d4b98), 0x2a)
        // (RE-READ the txm word each iteration).
        void* head = nullptr;
        if (is::s_getTxmDatHead)
            head = is::s_getTxmDatHead(txmWord(), 0x2a);
        void* sp = nullptr;
        if (is::s_entryFastSprite)
            sp = is::s_entryFastSprite(nullptr, head,
                                       reinterpret_cast<void*>(regsp));
        // 001d648a: slot[i] = sp (0x6d4d9c + 4*i; the slot index i is READ
        // BEFORE the 001d648c increment).
        uint32_t* slot = tbl + (0x2c / 4) + i;
        *slot = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sp));
        // 001d6490: attach RE-READ from 0x6d4d94.
        void* attachReload = reinterpret_cast<void*>(tbl[0x24 / 4]);
        // 001d6494: sp+0x28 = 0xc0.
        if (sp)
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(sp) + 0x28) = 0xc0;
        // 001d6498: sp+0x20 = 0x18.
        if (sp)
            *reinterpret_cast<uint32_t*>(
                reinterpret_cast<uint8_t*>(sp) + 0x20) = 0x18;
        // 001d64a2: setSprAttach(attach, i, sp, j, 8).
        if (is::s_setSprAttach)
            is::s_setSprAttach(attachReload, i, sp, j, 8);
    }
}

}  // namespace dgf
