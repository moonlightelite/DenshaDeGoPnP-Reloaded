// src/graphics/end_score_init.h — the byte-exact port of initEndScore
// (0x1b8441), the full-route-completion results-tally screen builder
// (BLOCK_H_WINLOSE.md H2.5): it tears down the previous screen's 4
// sprite-move + 4 sprite-attach entries and 17 sprite slots, stamps the
// endscore state block (endscore = 1, the diagram/route/schedule params),
// builds the 4 digit-group slide-in clusters (entrySprAttachID +
// entrySprMoveSlowdown at 0.2f), then creates the 17 display sprites
// (station-name pair, the two numeric readouts' digit rows) with per-slot
// layout words and the 0x606060-gray colour pass.
//
// Source of truth: Ghidra program `dgf` — initEndScore @ 0x1b8441 (Thumb;
// the disassembly lists the entry at 0x1b8440, 400 instructions, body to
// 0x1b8970, literal pool 0x1b8768-0x1b876f). Raw disassembly (GROUND
// TRUTH) verified instruction-by-instruction:
//
// 001b8440: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
// 001b8444: movw r9, #0x23b4  ┐
// 001b8448: movt r9, #0x6d    ┘ r9 = 0x6d23b4 (the endscore state base)
// 001b844c: sub sp, #0x24
// 001b844e: mov r7, r0         │ r7 = param_1 (diagramGroup)
// 001b8450: mov r6, r1         │ r6 = param_2 (routeIdx)
// 001b8452: mov r8, r2         │ r8 = param_3 (scheduletbl)
// 001b8454: add.w r4, r9, #0x80 │ r4 = 0x6d2434 (move-id slot 0)
// 001b8458: add.w r5, r9, #0x90 │ r5 = 0x6d2444 (loop end)
// ── loop 1: the 4 move+attach tears (r4 = 0x6d2434..0x6d2440) ──────────────
// 001b845c: mov r0, r4
// 001b845e: bl 0x0020db1c       │ cancelSprMove(r4)
// 001b8462: sub.w r0, r4, #0x10 │ r0 = r4 - 0x10 (the attach slot)
// 001b8466: adds r4, #0x4
// 001b8468: bl 0x0020d914       │ cancelSprAttach(r4 - 0x10)
// 001b846c: cmp r4, r5
// 001b846e: bne 0x001b845c
// ── loop 2: the 17 sprite cancels (r4 = 0x6d23e0..0x6d2420) ────────────────
// 001b8470: ldr r4, [0x001b8768] │ r4 = 0x6d23e0 (literal pool)
// 001b8472: add.w r5, r4, #0x44  │ r5 = 0x6d2424
// 001b8476: mov r0, r4
// 001b8478: adds r4, #0x4
// 001b847a: bl 0x001b15cc       │ cancelSprite(r4)
// 001b847e: cmp r4, r5
// 001b8480: bne 0x001b8476
// ── state init ──────────────────────────────────────────────────────────────
// 001b8482: movs r3, #0x0
// 001b8484: movs r2, #0x1
// 001b8486: str.w r7, [r9,#0x8] │ +0x08 = param_1 (diagramGroup)
// 001b848a: movw r7, #0x5180  ┐
// 001b848e: str.w r6, [r9,#0xc] │ +0x0c = param_2 (routeIdx)
// 001b8492: movt r7, #0x42   ┘  │ r7 = 0x425180 (the 4-int attach-id table)
// 001b8496: str.w r8, [r9,#0x24] │ +0x24 = param_3 (scheduletbl)
// 001b849a: mov r6, r3         │ r6 = 0 (the table cursor)
// 001b849c: stm r9, {r2,r3}    │ +0x00 = 1 (endscore), +0x04 = 0
// ── loop 3: the 4 digit-group clusters (r6 = 0,4,8,0xc) ────────────────────
// 001b84a0: movw r9, #0x23b4  ┐
// 001b84a4: movt r9, #0x6d   ┘  │ r9 reloaded (clobbered by loop 2)
// 001b84a8: mov r4, r9         │ r4 = 0x6d23b4 (slot cursor)
// 001b84aa: ldr r3, [r7,r6]    │ r3 = attachTable[r6/4]
// 001b84ac: mov.w r1, #0x280
// 001b84b0: mov.w r2, #0x186
// 001b84b4: mov.w r0, #0xffffffff │ r0 = -1
// 001b84b8: bl 0x0020d89c       │ P = entrySprAttachID(-1, 0x280, 0x186, r3)
// 001b84bc: mov r1, r0         │ r1 = P
// 001b84be: ldr r2, [r0,#0x0]  │ r2 = P[0]
// 001b84c0: ldr.w r3, [r1,#0x4]! │ r3 = P[1]; r1 = P + 4
// 001b84c4: adds r6, #0x4
// 001b84c6: str r0, [r4,#0x70] │ *(base + 0x70) = P  (attach slots +0x70..+0x7c)
// 001b84c8: adds r4, #0x4
// 001b84ca: vldr.32 s0, [pc,#0x2a0] │ s0 = 0.2f (literal 0x3e4ccccd @ 0x1b876c)
// 001b84ce: bl 0x0020da18       │ M = entrySprMoveSlowdown(P, P+1, P[0], P[1], 0.2f)
// 001b84d2: cmp r6, #0x10
// 001b84d4: str r0, [r4,#0x7c] │ *(base + 0x7c) = M  (move slots +0x80..+0x8c)
// 001b84d6: bne 0x001b84aa
// ── S0: the score-panel sprite (idx 1) ──────────────────────────────────────
// 001b84d8: bl 0x001b8048       │ txm = getEndManageTxm()
// 001b84dc: movs r1, #0x1
// 001b84de: movs r4, #0x0
// 001b84e0: bl 0x00213ffc       │ head = getTxmDatHead(txm, 1)
// 001b84e4: movw r2, #0x9d60  ┐
// 001b84e8: mov r1, r0        ┤
// 001b84ea: movt r2, #0x58   ┘ │ r2 = 0x589d60 (the regsprite struct)
// 001b84ee: mov r0, r4         │ r0 = 0 (H_WIN)
// 001b84f0: bl 0x001b15f8       │ S0 = entryFastSprite(0, head, 0x589d60)
// 001b84f4: movs r5, #0x2
// 001b84f6: mov.w lr, #0x70
// 001b84fa: mov r7, r0
// 001b84fc: mov r3, r4
// 001b84fe: str.w r7, [r9,#0x2c] │ +0x2c = S0
// 001b8502: mov r2, r7
// 001b8504: ldr.w r0, [r9,#0x70] │ r0 = P0
// 001b8508: mov r1, r4
// 001b850a: str.w lr, [r7,#0x28] │ S0+0x28 = 0x70
// 001b850e: movw r10, #0x6060 ┐
// 001b8512: str r6, [r7,#0x24]  │ S0+0x24 = 0x10 (r6 = the loop-3 table
//                                │  cursor: 4 increments of 0x4, still
//                                │  0x10 at loop exit — NOT reloaded)
// 001b8514: movt r10, #0x60  ┘  │ r10 = 0x60606060 (the gray RGB)
// 001b8518: str r6, [r7,#0x20]  │ S0+0x20 = 0x10 (r6 still the cursor)
// 001b851a: mvn r6, #0x1         │ r6 = -2 (the S1/S2 attach tail)
// 001b851e: str r4, [r7,#0x2c]  │ S0+0x2c = 0
// 001b8520: mov.w r11, #0x0      │ r11 = 0 (the colour no-op OR)
// 001b8524: str r5, [sp,#0x0]    │ stack arg = 2
// 001b8526: mov r8, r4
// 001b8528: bl 0x0020d920       │ setSprAttach(P0, 0, S0, 0, 2)
// ── S1/S2/S3: the 0x4e/0x4e/0x16 sprites + gray pass ───────────────────────
// 001b852c: bl 0x001b8048       │ (txm = getEndManageTxm(); head = getTxmDatHead(txm,
// 001b8530: movs r1, #0x4e       │  0x4e/0x4e/0x16); S = entryFastSprite(0, head,
// 001b8532: bl 0x00213ffc       │  0x589d60) — the same triple at
//                                 │  0x1b852c/0x1b85c0/0x1b8654)
// 001b8546: mov r7, r0           │ S1
// 001b8548: mov r1, r5           │ r1 = 2
// 001b854a: mov r2, r7
// 001b854c: str r6, [sp,#0x0]    │ stack arg = -2
// 001b854e: movs r3, #0x1c
// 001b8550: ldr.w r0, [r9,#0x74] │ r0 = P1
// 001b8554: str.w r7, [r9,#0x38] │ +0x38 = S1
// 001b8558: bl 0x0020d920        │ setSprAttach(P1, 2, S1, 0x1c, -2)
// 001b855c..001b85bc: the gray pass on S1 (see adjustSpriteGray below);
// 001b85c0..: S2 = entryFastSprite(0, getTxmDatHead(getEndManageTxm(), 0x4e),
//              0x589d60); +0x3c = S2; setSprAttach(P1, 3, S2, 0x8a, -2);
//              gray pass on S2 (0x1b85f0..0x1b8650);
// 001b8654..: S3 = entryFastSprite(0, getTxmDatHead(getEndManageTxm(), 0x16),
//              0x589d60); +0x40 = S3; setSprAttach(P1, 4, S3, 0x7a, 2);
//              gray pass on S3 (0x1b8684..0x1b86d4).
// ── loop 4: 2 digits (idx 0xc), slots +0x30/+0x34 ───────────────────────────
// 001b86d8: bl 0x001b8048       │ (idx 0xc triple per iteration)
// 001b86f6: add.w r1, r9, r8, lsl #0x2 │ slot = base + r8*4
// 001b86fa: movs r2, #0x2        │ stack arg = 2
// 001b86fc: str r2, [sp,#0x0]
// 001b86fe: add.w r3, r8, r8, lsl #0x3 │ r3 = r8*9 (the attach offset)
// 001b8702: str r0, [r1,#0x30]  │ *(base + r8*4 + 0x30) = S  (slots +0x30,+0x34)
// 001b8704: mov r2, r0
// 001b8706: mov r1, r8
// 001b8708: ldr.w r0, [r9,#0x74] │ r0 = P1
// 001b870c: add.w r8, r8, #0x1
// 001b8714: bl 0x0020d920        │ setSprAttach(P1, i, S, i*9, 2)
// 001b8718: cmp.w r8, #0x2
// 001b871c: bne 0x001b86d8
// ── S4: station-name sprite A (idx 1), slot +0x50 ──────────────────────────
// 001b871e: bl 0x001b8048       │ (idx 1 triple)
// 001b873a: movs r7, #0x40
// 001b873c: mov r3, r0           │ S4
// 001b873e: movs r1, #0x14
// 001b8740: str r3, [r4,#0x50]  │ +0x50 = S4  (r4 = 0x6d23b4 reloaded)
// 001b8742: ldr r0, [r4,#0x78]  │ r0 = P2
// 001b8744: mov r2, r3
// 001b8746: str r1, [r3,#0x24]  │ S4+0x24 = 0x14
// 001b8748: movs r1, #0x3
// 001b874a: str r7, [r3,#0x20]  │ S4+0x20 = 0x40
// 001b874c: mov r6, r5           │ r6 = 0
// 001b874e: str r5, [r3,#0x28]  │ S4+0x28 = 0
// 001b8750: add.w r10, r4, #0x44 │ r10 = 0x6d23f8 (loop 5 slot cursor)
// 001b8754: str r5, [r3,#0x2c]  │ S4+0x2c = 0
// 001b8756: movs r3, #0x2f
// 001b8758: str r5, [sp,#0x0]    │ stack arg = 0
// 001b875a: mov r8, r5
// 001b875c: mov.w r11, #0x1c     │ r11 = 0x1c (the offset seed)
// 001b8760: bl 0x0020d920        │ setSprAttach(P2, 3, S4, 0x2f, 0)
// 001b8764: b 0x001b8770          │ (jumps over the literal pool 0x1b8768-0x1b876f)
// ── loop 5: 3 digits (idx 2), slots +0x44/+0x48/+0x4c, offsets 0x1c..-2 ────
// 001b8770: bl 0x001b8048       │ (idx 2 triple per iteration)
// 001b8794: mov r1, r6           │ i
// 001b8796: str.w r0, [r10,#0x0] │ *(0x6d23f8 + i*4) = S
// 001b879a: mov r2, r0
// 001b879c: mov r3, r11          │ the offset
// 001b879e: ldr.w r0, [r9,#0x78] │ r0 = P2
// 001b87a2: adds r6, #0x1
// 001b87a4: str.w r8, [sp,#0x0]  │ stack arg = 0
// 001b87a8: sub.w r11, r11, #0xe │ offset -= 0xe
// 001b87ac: bl 0x0020d920        │ setSprAttach(P2, i, S, 0x1c - i*0xe, 0)
// 001b87b0: ldr.w r1, [r10],#0x4 │ r1 = S; r10 += 4
// 001b87b4: cmp r6, #0x3
// 001b87b6: mov.w r7, #0x0       │ (the next section's H_WIN seed)
// 001b87ba..001b8836: gray pass on S.
// 001b883a: bne 0x001b8770
// ── S5: station-name sprite B (idx 1), slot +0x6c ──────────────────────────
// 001b883c: ldr r5, [sp,#0xc]   │ r5 = 0x6d23b4 (the base stashed at 0x1b878e)
// 001b883e: movs r4, #0x14
// 001b8840: bl 0x001b8048       │ (idx 1 triple)
// 001b885c: movs r1, #0x48
// 001b885e: mov r3, r0           │ S5
// 001b8860: movs r2, #0x28
// 001b8862: str r3, [r5,#0x6c]  │ +0x6c = S5
// 001b8864: ldr r0, [r5,#0x7c]  │ r0 = P3
// 001b8866: add.w r10, r5, #0x54 │ r10 = 0x6d2408 (loop 6 slot cursor)
// 001b886a: str r1, [r3,#0x28]  │ S5+0x28 = 0x48
// 001b886c: movs r1, #0x6
// 001b886e: str r2, [r3,#0x20]  │ S5+0x20 = 0x28
// 001b8870: mov r2, r3
// 001b8872: str r7, [r3,#0x2c]  │ S5+0x2c = 0
// 001b8874: mov r8, r7           │ r8 = 0
// 001b8876: str r4, [r3,#0x24]  │ S5+0x24 = 0x14
// 001b8878: movs r3, #0x59
// 001b887a: str r7, [sp,#0x0]    │ stack arg = 0
// 001b887c: mov.w r11, #0x46     │ r11 = 0x46 (the offset seed)
// 001b8880: bl 0x0020d920        │ setSprAttach(P3, 6, S5, 0x59, 0)
// ── loop 6: 6 digits (idx 2), slots +0x54..+0x68, offsets 0x46..-2 ─────────
// 001b8884: bl 0x001b8048       │ (idx 2 triple per iteration)
// 001b88a0: mov r4, r0           │ S
// 001b88a2: str.w r0, [r10,#0x0] │ *(0x6d2408 + i*4) = S
// 001b88a6: mov r2, r0
// 001b88a8: ldr.w r0, [r9,#0x7c] │ r0 = P3
// 001b88ac: str r5, [r4,#0x20]  │ S+0x20 = 0x10
// 001b88ae: movs r5, #0x14
// 001b88b0: mov r1, r6           │ i
// 001b88b2: str.w r8, [r4,#0x2c] │ S+0x2c = 0
// 001b88b6: mov r3, r11          │ the offset
// 001b88b8: str.w r8, [r4,#0x28] │ S+0x28 = 0
// 001b88bc: str r5, [r4,#0x24]  │ S+0x24 = 0x14
// 001b88be: adds r6, #0x1
// 001b88c0: str.w r8, [sp,#0x0]  │ stack arg = 0
// 001b88c4: sub.w r11, r11, #0xe │ offset -= 0xe
// 001b88c8: bl 0x0020d920        │ setSprAttach(P3, i, S, 0x46 - i*0xe, 0)
// 001b88cc: ldr.w r4, [r10],#0x4 │ r4 = S; r10 += 4
// 001b88d0: cmp r6, #0x6
// 001b88d2..001b8968: gray pass on S.
// 001b896c: bne 0x001b8884
// 001b896e: add sp, #0x24
// 001b8970: pop.w {r4,r5,r6,r7,r8,r9,r10,r11,pc}
//
// Decompiler output (control flow identical; it misnames the 0x425180 table
// as the local "athmax" and mislabels the sprite-slot array bases):
//
//   void initEndScore(int diagramGroup, int routeIdx, _scheduletbl* sched)
//   {
//     for (k = 0; k < 4; k++) {
//       cancelSprMove(&moves[k]);          // 0x6d2434 + k*4
//       cancelSprAttach(&attaches[k]);     // 0x6d2424 + k*4 (move - 0x10)
//     }
//     for (k = 0; k < 17; k++) cancelSprite(&sprites[k]); // 0x6d23e0..0x6d2420
//     endscore = 1;  block+4 = 0;  block+8 = diagramGroup;
//     block+0xc = routeIdx;  block+0x24 = sched;
//     for (i = 0; i < 4; i++) {
//       int* P = entrySprAttachID(-1, 0x280, 0x186, attachTable[i]);
//       attaches[i] = P;                              // +0x70 + i*4
//       moves[i] = entrySprMoveSlowdown(P, P+1, P[0], P[1], 0.2f); // +0x80 + i*4
//     }
//     S0 = makeSprite(1);  block+0x2c = S0;
//     S0[0x28]=0x70; S0[0x24]=0x10; S0[0x20]=0x10; S0[0x2c]=0;
//     setSprAttach(attaches[0], 0, S0, 0, 2);
//     S1 = makeSprite(0x4e); block+0x38 = S1;
//     setSprAttach(attaches[1], 2, S1, 0x1c, -2); grayPass(S1);
//     S2 = makeSprite(0x4e); block+0x3c = S2;
//     setSprAttach(attaches[1], 3, S2, 0x8a, -2); grayPass(S2);
//     S3 = makeSprite(0x16); block+0x40 = S3;
//     setSprAttach(attaches[1], 4, S3, 0x7a, 2);    grayPass(S3);
//     for (i = 0; i < 2; i++) { S = makeSprite(0xc); block+0x30+i*4 = S;
//       setSprAttach(attaches[1], i, S, i*9, 2); }
//     S4 = makeSprite(1); block+0x50 = S4;
//     S4[0x24]=0x14; S4[0x20]=0x40; S4[0x28]=0; S4[0x2c]=0;
//     setSprAttach(attaches[2], 3, S4, 0x2f, 0);
//     for (i = 0; i < 3; i++) { S = makeSprite(2); block+0x44+i*4 = S;
//       setSprAttach(attaches[2], i, S, 0x1c - i*0xe, 0); grayPass(S); }
//     S5 = makeSprite(1); block+0x6c = S5;
//     S5[0x28]=0x48; S5[0x20]=0x28; S5[0x2c]=0; S5[0x24]=0x14;
//     setSprAttach(attaches[3], 6, S5, 0x59, 0);
//     for (i = 0; i < 6; i++) { S = makeSprite(2); block+0x54+i*4 = S;
//       S[0x20]=0x10; S[0x2c]=0; S[0x28]=0; S[0x24]=0x14;
//       setSprAttach(attaches[3], i, S, 0x46 - i*0xe, 0); grayPass(S); }
//   }
//   where makeSprite(idx) = entryFastSprite(0, getTxmDatHead(getEndManageTxm(),
//   idx), 0x589d60) and grayPass(S) rewrites the words at S+0x30/+0x38/+0x40/
//   +0x48 to (word & 0xff000000) | 0x60606060 (the +0x34/+0x3c/+0x44/+0x4c
//   words are ldr/str round-trips of their own value — no-ops).
//
// ── Process-global layout (32-bit ARM, verified) ────────────────────────────
//   0x6d23b4  endscore state block (base; +0 = the endscore state word):
//     +0x00  endscore       — store 1
//     +0x04  (block+4)      — store 0
//     +0x08  diagramGroup   — store param_1
//     +0x0c  routeIdx       — store param_2
//     +0x24  scheduletbl    — store param_3
//     +0x2c  S0 sprite; +0x30 loop4[0]; +0x34 loop4[1]; +0x38 S1;
//            +0x3c S2; +0x40 S3; +0x44 loop5[0]; +0x48 loop5[1];
//            +0x4c loop5[2]; +0x50 S4; +0x54..+0x68 loop6[0..5];
//            +0x6c S5                          (the 17 sprite slots,
//                                               cancelSprite range +0x2c..+0x6c)
//     +0x70..+0x7c  attaches[0..3] — the entrySprAttachID int* slots
//                                  (cancelSprAttach range)
//     +0x80..+0x8c  moves[0..3]    — the entrySprMoveSlowdown id slots
//                                  (cancelSprMove range)
//   0x425180  attachTable  — READ: 4 int32 (the per-cluster attach ids)
//   0x589d60  regsprite    — the fixed _regsprite struct passed (BY
//                            POINTER) to every entryFastSprite
//
// ── Callee side-effects (9 callees, the exact call shapes) ──────────────────
//   cancelSprMove @ 0x20db1c:      void (void* move)      — 4 calls (loop 1)
//   cancelSprAttach @ 0x20d914:    void (void* attach)    — 4 calls (loop 1)
//   cancelSprite @ 0x1b15cc:       void (void* sprite)    — 17 calls (loop 2)
//   entrySprAttachID @ 0x20d89c:   int* (int, int, int, int) — 4 calls (loop 3;
//     (-1, 0x280, 0x186, attachTable[i])); the return is STORED + deref'd
//   entrySprMoveSlowdown @ 0x20da18: uint32_t (int*, int*, int, int, float)
//     — 4 calls (loop 3; (P, P+1, P[0], P[1], 0.2f)); the return is STORED
//   getEndManageTxm @ 0x1b8048:    void* ()               — 17 calls
//   getTxmDatHead @ 0x213ffc:      void* (void* txm, int idx) — 17 calls
//   entryFastSprite @ 0x1b15f8:    void* (int hwin, void* head, void* reg)
//     — 17 calls (hwin always 0; reg = 0x589d60); the return is a sprite
//   setSprAttach @ 0x20d920:       void (void*, int, void*, int, int) — 17 calls
//     (the 5th arg is the stack arg in the original: 2/-2/0 as noted)
//
// ── Porting conventions (matching cursor2_move.h / auto_run_init.h) ─────────
//  * The original is a 32-bit ARM binary; the 32-bit addresses above are the
//    audit trail. What is preserved byte-exactly is the BEHAVIOUR: the exact
//    sequence of operations and their arguments, in the original's address
//    order.
//  * The 9 callees are SEAMS: file-static inline function pointers the test
//    binds to recording fixtures and the host binds to the real native_ports
//    targets at integration. They are called UNCONDITIONALLY (the original
//    always calls; its return values feed the following stores) — an
//    unbound seam is a null-deref in the original too.
//  * The endscore block, the attach table and the regsprite pointer are
//    SEAMS: file-static inline slot pointers the test binds to fixtures.
//  * The gray pass: the original's ldr/str round-trips on +0x34/+0x3c/+0x44/
//    +0x4c (read a word, write the same word) are no-ops — omitted.
//  * Hardening (not in the original, noted per site): a null endscore block
//    or a null attach table returns at the top instead of faulting (the
//    original always has both).
//
// ── UNBOUND in the host (not live) ──────────────────────────────────────────
//  The stub dgf::initEndScore(int,int,void*) in native_ports.h:9948 stays
//  no-op; at integration a forwarder calls impl_initEndScore as-is (the
//  signature matches the stub: (int,int,void*)). The seams are bound there
//  (the cancelSprMove/cancelSprAttach/cancelSprite/entrySprAttachID/
//  entrySprMoveSlowdown/getEndManageTxm/getTxmDatHead/entryFastSprite/
//  setSprAttach native_ports targets, the endscore-block mirror in the
//  session state, the attach-table mirror and the regsprite mirror). Until
//  then the byte-exact test (tests/end_score_init_test.cpp) is the only
//  consumer; it supplies the fixtures.
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace end_score_init_detail {

// ── Function seams (original addresses, exact call shapes) ──────────────────
using CancelSprMoveFn = void (*)(void*);            // 0x20db1c
inline CancelSprMoveFn s_cancelSprMove = nullptr;
inline void bindCancelSprMove(CancelSprMoveFn f) { s_cancelSprMove = f; }

using CancelSprAttachFn = void (*)(void*);          // 0x20d914
inline CancelSprAttachFn s_cancelSprAttach = nullptr;
inline void bindCancelSprAttach(CancelSprAttachFn f) { s_cancelSprAttach = f; }

using CancelSpriteFn = void (*)(void*);             // 0x1b15cc
inline CancelSpriteFn s_cancelSprite = nullptr;
inline void bindCancelSprite(CancelSpriteFn f) { s_cancelSprite = f; }

using EntrySprAttachIDFn = int32_t* (*)(int32_t, int32_t, int32_t, int32_t);
inline EntrySprAttachIDFn s_entrySprAttachID = nullptr;  // 0x20d89c
inline void bindEntrySprAttachID(EntrySprAttachIDFn f) {
    s_entrySprAttachID = f;
}

using EntrySprMoveSlowdownFn = uint32_t (*)(int32_t*, int32_t*, int32_t, int32_t, float);
inline EntrySprMoveSlowdownFn s_entrySprMoveSlowdown = nullptr;  // 0x20da18
inline void bindEntrySprMoveSlowdown(EntrySprMoveSlowdownFn f) {
    s_entrySprMoveSlowdown = f;
}

using GetEndManageTxmFn = void* (*)();              // 0x1b8048
inline GetEndManageTxmFn s_getEndManageTxm = nullptr;
inline void bindGetEndManageTxm(GetEndManageTxmFn f) { s_getEndManageTxm = f; }

using GetTxmDatHeadFn = void* (*)(void*, int32_t);  // 0x213ffc
inline GetTxmDatHeadFn s_getTxmDatHead = nullptr;
inline void bindGetTxmDatHead(GetTxmDatHeadFn f) { s_getTxmDatHead = f; }

using EntryFastSpriteFn = void* (*)(int32_t, void*, void*);  // 0x1b15f8
inline EntryFastSpriteFn s_entryFastSprite = nullptr;
inline void bindEntryFastSprite(EntryFastSpriteFn f) { s_entryFastSprite = f; }

using SetSprAttachFn = void (*)(void*, int32_t, void*, int32_t, int32_t);
inline SetSprAttachFn s_setSprAttach = nullptr;     // 0x20d920
inline void bindSetSprAttach(SetSprAttachFn f) { s_setSprAttach = f; }

// ── Global-data seams (bindable slot pointers; 32-bit addresses in comments) ─
inline uint8_t* p_endScoreBlock = nullptr;  // 0x6d23b4 (the state block; the
                                            //   sprite slots +0x2c..+0x6c,
                                            //   the attach slots +0x70..+0x7c,
                                            //   the move slots +0x80..+0x8c)
inline int32_t* p_attachTable = nullptr;    // 0x425180 (4 int32 attach ids)
inline void* p_regsprite = reinterpret_cast<void*>(0x589d60);  // the fixed
                                            //   _regsprite struct pointer

// ── The gray pass (the inlined 8-word colour block at 5 sites) ──────────────
// S+0x30/+0x38/+0x40/+0x48 := (word & 0xff000000) | 0x60606060 — the OR
// constant is the full 32-bit r10 (0x60606060), so the TOP byte is OR'd with
// 0x60 too (verified: 001b8574: orr.w r0, r2, r10). The +0x34/+0x3c/+0x44/
// +0x4c words are ldr/str (| 0) round-trips of their own value (no-ops,
// omitted).
inline void grayPassSprite(uint8_t* s) {
    uint32_t* w = reinterpret_cast<uint32_t*>(s);
    const uint32_t k = 0x60606060u;
    w[0x30 / 4] = (w[0x30 / 4] & 0xff000000u) | k;
    w[0x38 / 4] = (w[0x38 / 4] & 0xff000000u) | k;
    w[0x40 / 4] = (w[0x40 / 4] & 0xff000000u) | k;
    w[0x48 / 4] = (w[0x48 / 4] & 0xff000000u) | k;
}

}  // namespace end_score_init_detail

// ── initEndScore (0x1b8441) — the byte-exact port ───────────────────────────
// Signature matches the native_ports.h stub (int, int, void*).
inline void impl_initEndScore(int diagramGroup, int routeIdx, void* sched) {
    namespace es = end_score_init_detail;
    uint8_t* base = es::p_endScoreBlock;
    // Hardening: the original always has the block + the table.
    if (!base || !es::p_attachTable) return;
    uint32_t* w = reinterpret_cast<uint32_t*>(base);
    const int32_t* tbl = es::p_attachTable;
    void* reg = es::p_regsprite;

    // ── loop 1 (0x1b845c-0x1b846e): the 4 move+attach tears ──────────────
    for (int k = 0; k < 4; ++k) {
        es::s_cancelSprMove(w + 0x80 / 4 + k);          // 0x6d2434 + k*4
        es::s_cancelSprAttach(w + 0x70 / 4 + k);        // 0x6d2424 + k*4
    }
    // ── loop 2 (0x1b8470-0x1b8480): the 17 sprite cancels ────────────────
    for (int k = 0; k < 17; ++k) {
        es::s_cancelSprite(w + 0x2c / 4 + k);           // 0x6d23e0 + k*4
    }
    // ── state init (0x1b8482-0x1b849c), in store order ───────────────────
    w[0x08 / 4] = static_cast<uint32_t>(diagramGroup);  // +0x08 = param_1
    w[0x0c / 4] = static_cast<uint32_t>(routeIdx);      // +0x0c = param_2
    w[0x24 / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sched));
                                                         // +0x24 = param_3
    w[0x00 / 4] = 1;                                    // +0x00 = endscore
    w[0x04 / 4] = 0;                                    // +0x04 = 0

    // ── loop 3 (0x1b84a0-0x1b84d6): the 4 digit-group clusters ───────────
    for (int i = 0; i < 4; ++i) {
        // 0x1b84aa: ldr r3, [r7,r6] — the attach id (cursor i*4).
        const int32_t attachId = tbl[i];
        // 0x1b84ac-0x1b84b8: entrySprAttachID(-1, 0x280, 0x186, attachId).
        int32_t* P = es::s_entrySprAttachID(-1, 0x280, 0x186, attachId);
        // 0x1b84be/0x1b84c0: P[0], P[1] (r1 = P + 4 post-increment).
        const int32_t p0 = P[0];
        const int32_t p1 = P[1];
        // 0x1b84c6: str r0, [r4,#0x70] — the attach slot.
        w[0x70 / 4 + i] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(P));
        // 0x1b84ca/0x1b84ce: entrySprMoveSlowdown(P, P+1, P[0], P[1], 0.2f).
        const uint32_t M =
            es::s_entrySprMoveSlowdown(P, P + 1, p0, p1, 0.2f);
        // 0x1b84d4: str r0, [r4,#0x7c] — the move slot.
        w[0x80 / 4 + i] = M;
    }

    // makeSprite(idx): the getEndManageTxm/getTxmDatHead/entryFastSprite
    // triple (17 sites; the reg arg is the fixed 0x589d60 pointer).
    auto makeSprite = [&](int32_t idx) -> uint8_t* {
        void* txm = es::s_getEndManageTxm();
        void* head = es::s_getTxmDatHead(txm, idx);
        return static_cast<uint8_t*>(es::s_entryFastSprite(0, head, reg));
    };

    // ── S0 (0x1b84d8-0x1b8528) ────────────────────────────────────────────
    uint8_t* S0 = makeSprite(1);
    w[0x2c / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S0));
    uint32_t* s0 = reinterpret_cast<uint32_t*>(S0);
    s0[0x28 / 4] = 0x70;
    s0[0x24 / 4] = 0x10;  // 001b8512: str r6 — r6 = 0x10 (the loop-3 cursor)
    s0[0x20 / 4] = 0x10;  // 001b8518: str r6 — r6 still 0x10
    s0[0x2c / 4] = 0;
    es::s_setSprAttach(reinterpret_cast<void*>(w[0x70 / 4]), 0, S0, 0, 2);

    // ── S1 (0x1b852c-0x1b85bc) ────────────────────────────────────────────
    uint8_t* S1 = makeSprite(0x4e);
    w[0x38 / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S1));
    es::s_setSprAttach(reinterpret_cast<void*>(w[0x74 / 4]), 2, S1, 0x1c, -2);
    es::grayPassSprite(S1);

    // ── S2 (0x1b85c0-0x1b8650) ────────────────────────────────────────────
    uint8_t* S2 = makeSprite(0x4e);
    w[0x3c / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S2));
    es::s_setSprAttach(reinterpret_cast<void*>(w[0x74 / 4]), 3, S2, 0x8a, -2);
    es::grayPassSprite(S2);

    // ── S3 (0x1b8654-0x1b86d4) ────────────────────────────────────────────
    uint8_t* S3 = makeSprite(0x16);
    w[0x40 / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S3));
    es::s_setSprAttach(reinterpret_cast<void*>(w[0x74 / 4]), 4, S3, 0x7a, 2);
    es::grayPassSprite(S3);

    // ── loop 4 (0x1b86d8-0x1b871c): the 2 digits (idx 0xc) ────────────────
    for (int i = 0; i < 2; ++i) {
        uint8_t* S = makeSprite(0xc);
        w[0x30 / 4 + i] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S));
        es::s_setSprAttach(reinterpret_cast<void*>(w[0x74 / 4]), i, S, i * 9,
                           2);
    }

    // ── S4 (0x1b871e-0x1b8760) ────────────────────────────────────────────
    uint8_t* S4 = makeSprite(1);
    w[0x50 / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S4));
    uint32_t* s4 = reinterpret_cast<uint32_t*>(S4);
    s4[0x24 / 4] = 0x14;
    s4[0x20 / 4] = 0x40;
    s4[0x28 / 4] = 0;
    s4[0x2c / 4] = 0;
    es::s_setSprAttach(reinterpret_cast<void*>(w[0x78 / 4]), 3, S4, 0x2f, 0);

    // ── loop 5 (0x1b8770-0x1b883a): the 3 digits (idx 2), offsets 0x1c..-2 ─
    for (int i = 0; i < 3; ++i) {
        uint8_t* S = makeSprite(2);
        w[0x44 / 4 + i] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S));
        es::s_setSprAttach(reinterpret_cast<void*>(w[0x78 / 4]), i, S,
                           0x1c - i * 0xe, 0);
        es::grayPassSprite(S);
    }

    // ── S5 (0x1b883c-0x1b8880) ────────────────────────────────────────────
    uint8_t* S5 = makeSprite(1);
    w[0x6c / 4] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S5));
    uint32_t* s5 = reinterpret_cast<uint32_t*>(S5);
    s5[0x28 / 4] = 0x48;
    s5[0x20 / 4] = 0x28;
    s5[0x2c / 4] = 0;
    s5[0x24 / 4] = 0x14;
    es::s_setSprAttach(reinterpret_cast<void*>(w[0x7c / 4]), 6, S5, 0x59, 0);

    // ── loop 6 (0x1b8884-0x1b896c): the 6 digits (idx 2), offsets 0x46..-2 ─
    for (int i = 0; i < 6; ++i) {
        uint8_t* S = makeSprite(2);
        w[0x54 / 4 + i] =
            static_cast<uint32_t>(reinterpret_cast<uintptr_t>(S));
        uint32_t* s = reinterpret_cast<uint32_t*>(S);
        s[0x20 / 4] = 0x10;
        s[0x2c / 4] = 0;
        s[0x28 / 4] = 0;
        s[0x24 / 4] = 0x14;
        es::s_setSprAttach(reinterpret_cast<void*>(w[0x7c / 4]), i, S,
                           0x46 - i * 0xe, 0);
        es::grayPassSprite(S);
    }
}

}  // namespace dgf
