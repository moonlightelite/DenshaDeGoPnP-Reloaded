// src/graphics/proc_train_model.h - byte-exact port of procTrainModel
// (0x1b4a8c), the per-frame train-model processor: for each of the 3 train
// slots it handles the teardown countdown (XfreeN + 12-slot object-file
// release + CdCancelQueueFileByID), then - for loaded trains (loadState == 2
// at +0x294, carCount > 0 at +8) - dispatches on the train model id at +0x2c
// into the headmark pattern state machine (branches A/B/C driving the shared
// pattern-count/limit tables at 0x4235b0) with a per-car
// __settrainobjlink/__settrainattr/__setdiststatus/_lightscale loop, and
// always finishes with the shared tail (diststatus, lightscale, procBriTrain,
// and the per-car initLvlTxmTexture chain walk).
//
// Source of truth: Ghidra program `dgf` - procTrainModel @ 0x1b4a8c
// (Thumb-2; the disassembly lists the entry at 0x1b4a8c, 349 instructions,
// 940 code bytes in two ranges: 0x1b4a8c..0x1b4dc0 (820 B) and
// 0x1b4dcc..0x1b4e44 (120 B, the A-cnt0 obj-loop tail + pattern-advance
// shared code reached via `b` only)). 228 x 16-bit + 121 x 32-bit
// instructions; the 2-byte `nop` at 0x1b4dbe is an alignment pad inside the
// function. Raw disassembly (GROUND TRUTH), verified
// instruction-by-instruction with capstone against the raw .text bytes:
//
// 001b4a8c: push {r4,r5,r6,r7,r8,r9,r10,r11,lr}
// 001b4a90: movw r6, #0xce8
// 001b4a94: movt r6, #0x6d            ; r6 = 0x6d0ce8 (_trainsys)
// 001b4a98: movs r5, #0               ; r5 = i = 0 (byte index, +4 per train)
// 001b4a9a: movw r10, #0x35b0
// 001b4a9e: sub  sp, #0x14            ; [sp]=S, [sp+4]=r6, [sp+8]=i, [sp+0xc]=train+8
// 001b4aa0: mov  r4, r6               ; r4 = &train[i]
// 001b4aa2: add  r7, r6, #0x1b8        ; r7 = &train[i] + 0x1b8 (filebase[i])
// 001b4aa6: mov  r11, r5               ; r11 = 0 (null word)
// 001b4aa8: movt r10, #0x42            ; r10 = 0x4235b0 (pattern table)
//  --- per-train loop head (i = 0,4,8; 3 iterations; i = 12 exits) ---
// 001b4aac: ldr  r3, [r4, #0x24]       ; r3 = countdown
// 001b4aae: cbz  r3, #0x1b4aba         ; == 0 -> gate
// 001b4ab0: subs r3, #1
// 001b4ab2: cmp  r3, #0
// 001b4ab4: str  r3, [r4, #0x24]       ; countdown = countdown - 1
// 001b4ab6: ble  #0x1b4bd2             ; s<=0 -> TEARDOWN (signed)
//  --- gate ---
// 001b4aba: ldr  r3, [r4, #8]          ; r3 = carCount
// 001b4abc: cbz  r3, #0x1b4ac6         ; == 0 -> next train
// 001b4abe: ldr  r2, [r4, #0x294]      ; loadState
// 001b4ac2: cmp  r2, #2
// 001b4ac4: beq  #0x1b4ada             ; == 2 -> dispatch
//  --- next-train increment (loop end) ---
// 001b4ac6: adds r5, #4
// 001b4ac8: add  r4, r4, #0x2ac        ; train stride 0x2ac
// 001b4acc: cmp  r5, #0xc
// 001b4ace: add  r7, r7, #0x2ac        ; filebase stride 0x2ac
// 001b4ad2: bne  #0x1b4aac
// 001b4ad4: add  sp, #0x14
// 001b4ad6: pop  {r4,r5,r6,r7,r8,r9,r10,r11,pc}   ; return (i == 0xc)
//  --- dispatch on model = train[0x2c/4] ---
// 001b4ada: ldr  r2, [r4, #0x2c]
// 001b4adc: cmp  r2, #0x45
// 001b4ade: bgt  #0x1b4b2c             ; model > 0x45 (signed)
// 001b4ae0: cmp  r2, #0x43
// 001b4ae2: bge  #0x1b4b38             ; model >= 0x43 (signed) -> flag test
// 001b4ae4: cmp  r2, #0x3e
// 001b4ae6: bne  #0x1b4b86             ; != 0x3e -> TAIL
//  --- A branch (model == 0x3e or 0x9c) ---
// 001b4ae8: ldr  r1, [pc, #0x2d4]      ; r1 = P = 0x6d15f8 (hmCnt), pool 0x1b4dc0
// 001b4aea: ldr  r2, [r1, r5]          ; r2 = P[i] (cnt)
// 001b4aec: cmp  r2, #0
// 001b4aee: beq  #0x1b4dcc             ; cnt == 0 -> A-cnt0 (second code range)
// 001b4af2: add  r3, r1, #0x10         ; r3 = S = 0x6d1608 (hmPat)
// 001b4af6: movw r8, #0x35b0
// 001b4afa: ldr  r1, [r3, r5]          ; r1 = S[i] (pat)
// 001b4afc: movt r8, #0x42             ; r8 = 0x4235b0 (table base)
// 001b4b00: str  r3, [sp]              ; [sp] = S(i)
// 001b4b02: adds r3, r2, #1            ; r3 = cnt + 1 (newcnt)   [A-advance]
// 001b4b04: ldr  r2, [pc, #0x2b8]      ; r2 = P (pool #2)
// 001b4b06: add  r8, r8, r1, lsl #2    ; r8 = table + pat*4
// 001b4b0a: str  r3, [r2, r5]          ; P[i] = newcnt
// 001b4b0c: ldr  r2, [r8, #0x80]       ; limit = table[pat*4 + 0x80]
// 001b4b10: cmp  r3, r2
// 001b4b12: blt  #0x1b4b86             ; newcnt < limit (signed) -> TAIL
// 001b4b14: adds r1, #1                ; r1 = pat + 1
// 001b4b16: ldr  r2, [sp]              ; r2 = S(i)
// 001b4b18: add  r3, r10, r1, lsl #2   ; r3 = table + (pat+1)*4
// 001b4b1c: ldr  r3, [r3, #0x80]       ; next = table[(pat+1)*4 + 0x80]
// 001b4b20: str  r1, [r2, r5]          ; S[i] = pat + 1
// 001b4b22: cmp  r3, #0
// 001b4b24: bge  #0x1b4b80             ; next >= 0 (signed) -> TAIL (S[i] kept)
// 001b4b26: str  r11, [r2, r5]         ; S[i] = 0
// 001b4b2a: b    #0x1b4b80
//  --- model > 0x45 continuation ---
// 001b4b2c: cmp  r2, #0x9c
// 001b4b2e: beq  #0x1b4ae8             ; model == 0x9c -> A branch
// 001b4b30: blt  #0x1b4b86             ; model < 0x9c (signed) -> TAIL
// 001b4b32: subs r2, #0xa1
// 001b4b34: cmp  r2, #2
// 001b4b36: bhi  #0x1b4b86             ; (model - 0xa1) > 2 (unsigned) -> TAIL
//  --- flag test (model in [0x43,0x45] or [0xa1,0xa3]) ---
// 001b4b38: ldr  r2, [r4, #0x14]       ; flag
// 001b4b3a: bics r1, r2, #2
// 001b4b3e: bne  #0x1b4cda             ; (flag & ~2) != 0 -> B branch
// 001b4b42: ldr  r1, [pc, #0x27c]     ; r1 = P (pool 0x1b4dc0)
// 001b4b44: ldr  r2, [r1, r5]         ; r2 = P[i] (cnt)
// 001b4b46: cmp  r2, #0
// 001b4b48: beq.w #0x1b4d58           ; cnt == 0 -> C-cnt0
// 001b4b4c: add.w r3, r1, #0x10       ; r3 = S
// 001b4b50: movw r8, #0x35b0
// 001b4b54: ldr  r1, [r3, r5]         ; r1 = S[i] (pat)
// 001b4b56: movt r8, #0x42            ; r8 = 0x4235b0 (table)
// 001b4b5a: str  r3, [sp]             ; [sp] = S
// 001b4b5c: adds r3, r2, #1           ; r3 = cnt + 1 (newcnt)  [B/C-advance]
// 001b4b5e: ldr  r2, [pc, #0x260]     ; r2 = P (pool 0x1b4dc0)
// 001b4b60: add.w r8, r8, r1, lsl #2  ; r8 = table + pat*4
// 001b4b64: str  r3, [r2, r5]         ; P[i] = newcnt
// 001b4b66: ldr.w r2, [r8, #0xc8]     ; limit = table[pat*4 + 0xc8]
// 001b4b6a: cmp  r3, r2
// 001b4b6c: blt  #0x1b4b86            ; newcnt < limit (signed) -> TAIL
// 001b4b6e: adds r1, #1               ; r1 = pat + 1
// 001b4b70: ldr  r2, [sp]             ; r2 = S
// 001b4b72: add.w r3, sl, r1, lsl #2  ; r3 = table + (pat+1)*4
// 001b4b76: ldr.w r3, [r3, #0xc8]     ; next = table[(pat+1)*4 + 0xc8]
// 001b4b7a: str  r1, [r2, r5]         ; S[i] = pat + 1
// 001b4b7c: cmp  r3, #0
// 001b4b7e: blt  #0x1b4b26            ; next < 0 (signed) -> S[i] = 0; P[i] = 0
// 001b4b80: ldr  r3, [pc, #0x23c]     ; r3 = P
// 001b4b82: str.w fp, [r3, r5]        ; P[i] = 0
//  --- shared TAIL (0x1b4b86) ---
// 001b4b86: mov  r0, r4
// 001b4b88: bl   #0x1b2d58            ; __setdiststatus(train)
// 001b4b8c: mov  r0, r4
// 001b4b8e: bl   #0x1b4868            ; _lightscale(train)
// 001b4b92: ldr  r0, [r4, #0x28]      ; bri = train[0x28/4]
// 001b4b94: cbz  r0, #0x1b4b9a        ; == 0 -> skip
// 001b4b96: bl   #0x1b2250            ; procBriTrain(bri) (arg = the value train[0x28/4])
// 001b4b9a: ldr  r2, [r4, #8]         ; r2 = carCount
// 001b4b9c: ldr.w r8, [r4, #0x298]    ; r8 = car (car array)
// 001b4ba0: cmp  r2, #0
// 001b4ba2: ble  #0x1b4ac6            ; <= 0 (signed) -> next train
// 001b4ba4: mov  r3, r4
// 001b4ba6: mov.w sb, #0              ; j = 0
// 001b4baa: mov  r4, r8               ; r4 = car
// 001b4bac: mov  r8, r3               ; r8 = train (saved)
// 001b4bae: add.w sb, sb, #1          ; j += 1
// 001b4bb2: cbz  r4, #0x1b4bc6        ; car == 0 -> check
// 001b4bb4: ldr  r3, [r4, #0x3c]      ; p = car[0x3c/4]
// 001b4bb6: cbz  r3, #0x1b4bc6
// 001b4bb8: ldr  r3, [r3, #8]         ; q = p[8/4]
// 001b4bba: mov  r0, r3
// 001b4bbc: cbz  r3, #0x1b4bc6
// 001b4bbe: bl   #0x205920            ; initLvlTxmTexture(q) (arg = the value p[8/4])
// 001b4bc2: ldr.w r2, [r8, #8]        ; r2 = carCount (re-read)
// 001b4bc6: cmp  sb, r2
// 001b4bc8: add.w r4, r4, #0x60       ; car += 0x60
// 001b4bcc: blt  #0x1b4bae            ; j < carCount (signed) -> loop
// 001b4bce: mov  r4, r8               ; restore train
// 001b4bd0: b    #0x1b4ac6            ; next train
//  --- TEARDOWN (countdown reached 0) ---
// 001b4bd2: add.w r0, r4, #0x298    ; r0 = train + 0x298 (car-array field addr)
// 001b4bd6: bl   #0x1ad340          ; XfreeN(train + 0x298)
// 001b4bda: ldr  r1, [pc, #0x1e8]   ; r1 = 0x6d0ea0 (filebase[0] = trainsys+0x1b8)
// 001b4bdc: subs r3, r7, r6         ; r3 = r7 - 0x6d0ce8
// 001b4bde: add  r3, r1             ; r3 = filebase[k] + 0x1b8 (0x6d0f10 + k*0x2ac)
// 001b4be0: ldr  r2, [r3, #-0xe4]   ; r2 = cnt = filebase[0xd4/4]
// 001b4be4: cmp  r2, #0
// 001b4be6: ble  #0x1b4cbe          ; cnt <= 0 (signed) -> qf step
//  --- 12 unrolled slot clears (slot j = filebase + 0x14 + 4j, j = 0..11) ---
// 001b4be8: sub.w r1, r3, #0x1a4    ; r1 = &slot0
// 001b4bec: cmp  r2, #1
// 001b4bee: ldr  r0, [r1]           ; r0 = *slot0 (object; NO null check)
// 001b4bf0: str.w fp, [r0, #0x28]   ; obj[0x28/4] = 0 (fp = r11 = 0)
// 001b4bf4: str.w fp, [r1]          ; slot0 = 0
// 001b4bf8: beq  #0x1b4cbe          ; cnt == 1 -> qf (skip remaining slots)
// 001b4bfa: sub.w r1, r3, #0x1a0    ; slot1 ; cmp r2,#2; ldr/str/str/beq
// (slots 2..9 repeat the same 6-instruction pattern at 0x1b4c0c..0x1b4c9a,
//  subtract immediates 0x19c,0x198,0x194,0x190,0x18c,0x188,0x184,0x180 and
//  cmp values 3,4,5,6,7,8,9,0xa; each writes the slot UNCONDITIONALLY and
//  the beq (cmp cnt, j+1) skips the rest)
// 001b4c9c: sub.w r1, r3, #0x17c    ; slot10 (filebase + 0x3c)
// 001b4ca0: cmp  r2, #0xb
// 001b4ca2: ldr  r0, [r1]
// 001b4ca4: it   ne
// 001b4ca6: subne.w r2, r3, #0x178  ; r2 = &slot11 (filebase + 0x40) if cnt != 11
// 001b4caa: str.w fp, [r0, #0x28]   ; slot10obj[0x28/4] = 0
// 001b4cae: str.w fp, [r1]          ; slot10 = 0
// 001b4cb2: ittt ne
// 001b4cb4: ldrne r1, [r2]          ; slot11obj
// 001b4cb6: strne.w fp, [r1, #0x28] ; slot11obj[0x28/4] = 0
// 001b4cba: strne.w fp, [r2]        ; slot11 = 0
//  --- qf step ---
// 001b4cbe: sub.w r3, r3, #0x1a8    ; r3 = filebase + 0x10
// 001b4cc2: ldr  r3, [r3]           ; r3 = qf
// 001b4cc4: cmp  r3, #0
// 001b4cc6: ble  #0x1b4cd4          ; qf <= 0 (signed) -> countdown = 0
// 001b4cc8: ldr.w r0, [r4, #0x290]  ; r0 = train[0x290/4] (CdCancel arg1)
// 001b4ccc: add.w r1, r4, #0x1bc    ; r1 = train + 0x1bc (CdCancel arg2)
// 001b4cd0: bl   #0x1acca8          ; CdCancelQueueFileByID(r0, r1)
// 001b4cd4: str.w fp, [r4, #0x24]   ; countdown = 0
// 001b4cd8: b    #0x1b4aba          ; GATE (this train continues to be processed)
//  --- B branch ((flag & ~2) != 0) ---
// 001b4cda: ldr  r1, [pc, #0xe4]    ; r1 = P (0x6d15f8, pool 0x1b4dc0)
// 001b4cdc: ldr  r2, [r1, r5]       ; r2 = P[i] (cnt)
// 001b4cde: cmp  r2, #0
// 001b4ce0: bne.w #0x1b4b4c         ; cnt != 0 -> B/C-advance (pat = S(i))
// 001b4ce4: ldr  r2, [pc, #0xe0]    ; r2 = S (0x6d1608, pool 0x1b4dc8)
// 001b4ce6: movw r8, #0x35b0
// 001b4cea: movt r8, #0x42          ; r8 = 0x4235b0 (table)
// 001b4cee: ldr.w ip, [r4, #0x298]  ; ip = car array
// 001b4cf2: ldr  r1, [r2, r5]       ; r1 = S[i] (pat)
// 001b4cf4: str  r2, [sp]           ; [sp] = S
// 001b4cf6: add.w r2, sl, r1, lsl #2 ; r2 = table + pat*4
// 001b4cfa: ldr.w r2, [r2, #0xd8]   ; value = table[pat*4 + 0xd8] (kHmBInit)
// 001b4cfe: cmp  r2, #0
// 001b4d00: it   ge
// 001b4d02: strge r2, [r4, #0x18]   ; value >= 0: train[0x18/4] = value
// 001b4d04: cmp  r3, #0             ; r3 = carCount
// 001b4d06: ble.w #0x1b4e3c         ; <= 0 (signed) -> r2 = 0
// 001b4d0a: add.w r3, r4, #8        ; r3 = train + 8 (FIRST objlink 4th arg)
// 001b4d0e: str  r6, [sp, #4]
// 001b4d10: str  r5, [sp, #8]
// 001b4d12: mov.w sb, #0            ; j = 0
// 001b4d16: mov  r6, r3             ; r6 = train + 8 (attr arg1)
// 001b4d18: mov  r5, ip             ; r5 = car
// 001b4d1a: str  r3, [sp, #0xc]
// 001b4d1c: mov  r1, r5             ; r1 = car
// 001b4d1e: mov  r2, sb             ; r2 = j
// 001b4d20: mov  r0, r4             ; r0 = train
// 001b4d22: bl   #0x1b2478          ; __settrainobjlink(train, car, j, r3=train+8)
// 001b4d26: mov  r3, sb
// 001b4d28: mov  r2, r5
// 001b4d2a: mov  r1, r6
// 001b4d2c: mov  r0, r4
// 001b4d2e: bl   #0x1b259c          ; __settrainattr(train, train+8, car, j)
// 001b4d32: mov  r0, r4
// 001b4d34: add.w sb, sb, #1        ; j += 1
// 001b4d38: bl   #0x1b2d58          ; __setdiststatus(train)
// 001b4d3c: mov  r0, r4
// 001b4d3e: adds r5, #0x60          ; car += 0x60
// 001b4d40: bl   #0x1b4868          ; _lightscale(train)
// 001b4d44: ldr  r3, [r4, #8]       ; r3 = carCount (re-read)
// 001b4d46: cmp  sb, r3
// 001b4d48: blt  #0x1b4d1c          ; j < carCount (signed) -> loop
// 001b4d4a: ldr  r5, [sp, #8]
// 001b4d4c: ldr  r3, [pc, #0x70]    ; r3 = P
// 001b4d4e: ldr  r6, [sp, #4]
// 001b4d50: ldr  r2, [r3, r5]       ; r2 = P[i] (re-read)
// 001b4d52: adds r3, #0x10          ; r3 = S
// 001b4d54: ldr  r1, [r3, r5]       ; r1 = S[i] (re-read)
// 001b4d56: b    #0x1b4b5c          ; -> B/C-advance
//  --- C branch (flag & ~2) == 0, cnt == 0 ---
// 001b4d58: ldr  r2, [pc, #0x6c]    ; r2 = S (pool 0x1b4dc8)
// 001b4d5a: movw r8, #0x35b0
// 001b4d5e: movt r8, #0x42
// 001b4d62: ldr.w ip, [r4, #0x298]  ; ip = car array
// 001b4d66: ldr  r1, [r2, r5]       ; r1 = S[i] (pat)
// 001b4d68: str  r2, [sp]           ; [sp] = S
// 001b4d6a: add.w r2, sl, r1, lsl #2
// 001b4d6e: ldr.w r2, [r2, #0xb8]   ; value = table[pat*4 + 0xb8] (kHmCBInit)
// 001b4d72: cmp  r2, #0
// 001b4d74: it   ge
// 001b4d76: strge r2, [r4, #0x18]   ; value >= 0: train[0x18/4] = value
// 001b4d78: cmp  r3, #0             ; r3 = carCount
// 001b4d7a: ble  #0x1b4e3c          ; <= 0 (signed) -> r2 = 0
// 001b4d7c: add.w r2, r4, #8        ; r2 = train + 8
// 001b4d80: str  r6, [sp, #4]
// 001b4d82: str  r5, [sp, #8]
// 001b4d84: mov.w sb, #0            ; j = 0
// 001b4d88: mov  r5, ip             ; r5 = car
// 001b4d8a: mov  r6, r2             ; r6 = train + 8
// 001b4d8c: str  r2, [sp, #0xc]
// 001b4d8e: mov  r1, r5             ; r1 = car
// 001b4d90: mov  r2, sb             ; r2 = j
// 001b4d92: mov  r0, r4             ; r0 = train
// 001b4d94: bl   #0x1b2478          ; __settrainobjlink(train, car, j, r3=carCount)
// 001b4d98: mov  r3, sb
// 001b4d9a: mov  r2, r5
// 001b4d9c: mov  r1, r6
// 001b4d9e: mov  r0, r4
// 001b4da0: bl   #0x1b259c          ; __settrainattr(train, train+8, car, j)
// 001b4da4: mov  r0, r4
// 001b4da6: add.w sb, sb, #1
// 001b4daa: bl   #0x1b2d58          ; __setdiststatus(train)
// 001b4dae: mov  r0, r4
// 001b4db0: adds r5, #0x60
// 001b4db2: bl   #0x1b4868          ; _lightscale(train)
// 001b4db6: ldr  r3, [r4, #8]       ; carCount (re-read)
// 001b4db8: cmp  sb, r3
// 001b4dba: blt  #0x1b4d8e
// 001b4dbc: b    #0x1b4d4a          ; -> B post-obj re-read + B/C-advance
// 001b4dbe: nop                     ; (alignment pad inside the function)
//  --- A-cnt0 (second code range; cnt == 0, model == 0x3e or 0x9c) ---
// 001b4dcc: ldr  r2, [pc, #0x74]    ; r2 = S (seg2 pool 0x1b4e44)
// 001b4dce: movw r8, #0x35b0
// 001b4dd2: movt r8, #0x42
// 001b4dd6: ldr.w ip, [r4, #0x298]  ; ip = car array
// 001b4dda: ldr  r1, [r2, r5]       ; r1 = S[i] (pat)
// 001b4ddc: str  r2, [sp]           ; [sp] = S
// 001b4dde: add.w r2, sl, r1, lsl #2
// 001b4de2: ldr  r2, [r2, #0x48]    ; value = table[pat*4 + 0x48] (kHmAInit)
// 001b4de4: cmp  r2, #0
// 001b4de6: it   ge
// 001b4de8: strge r2, [r4, #0x18]   ; value >= 0: train[0x18/4] = value
// 001b4dea: cmp  r3, #0             ; r3 = carCount
// 001b4dec: ble  #0x1b4e40          ; <= 0 (signed) -> r2 = 0
// 001b4dee: add.w r1, r4, #8        ; r1 = train + 8
// 001b4df2: str  r6, [sp, #4]
// 001b4df4: str  r5, [sp, #8]
// 001b4df6: mov.w sb, #0            ; j = 0
// 001b4dfa: mov  r5, ip             ; r5 = car
// 001b4dfc: mov  r6, r1             ; r6 = train + 8
// 001b4dfe: str  r1, [sp, #0xc]
// 001b4e00: mov  r1, r5             ; r1 = car
// 001b4e02: mov  r2, sb             ; r2 = j
// 001b4e04: mov  r0, r4             ; r0 = train
// 001b4e06: bl   #0x1b2478          ; __settrainobjlink(train, car, j, r3=carCount)
// 001b4e0a: mov  r3, sb
// 001b4e0c: mov  r2, r5
// 001b4e0e: mov  r1, r6
// 001b4e10: mov  r0, r4
// 001b4e12: bl   #0x1b259c          ; __settrainattr(train, train+8, car, j)
// 001b4e16: mov  r0, r4
// 001b4e18: add.w sb, sb, #1
// 001b4e1c: bl   #0x1b2d58          ; __setdiststatus(train)
// 001b4e20: mov  r0, r4
// 001b4e22: adds r5, #0x60
// 001b4e24: bl   #0x1b4868          ; _lightscale(train)
// 001b4e28: ldr  r3, [r4, #8]       ; carCount (re-read)
// 001b4e2a: cmp  sb, r3
// 001b4e2c: blt  #0x1b4e00
// 001b4e2e: ldr  r5, [sp, #8]
// 001b4e30: ldr  r3, [pc, #0x14]    ; r3 = P (seg2 pool 0x1b4e48)
// 001b4e32: ldr  r6, [sp, #4]
// 001b4e34: ldr  r2, [r3, r5]       ; r2 = P[i] (re-read)
// 001b4e36: adds r3, #0x10          ; r3 = S
// 001b4e38: ldr  r1, [r3, r5]       ; r1 = S[i] (re-read)
// 001b4e3a: b    #0x1b4b02          ; -> A-advance
// 001b4e3c: movs r2, #0             ; cnt = 0 (B/C with carCount <= 0)
// 001b4e3e: b    #0x1b4b5c          ; -> B/C-advance
// 001b4e40: movs r2, #0             ; cnt = 0 (A with carCount <= 0)
// 001b4e42: b    #0x1b4b02          ; -> A-advance
//
// Semantics (verified against the decompiler + raw bytes):
//  * P = 0x6d15f8 (per-train headmark pattern count, int32[16]), S = 0x6d1608
//    (per-train headmark pattern index, int32[16]) - P and S are adjacent
//    globals 8 words apart (the literal pool at 0x1b4dc0..0x1b4dcc holds both
//    +0x10-derived addresses, so S = P + 0x10 is exact).
//  * The pattern table at 0x4235b0 is a struct-of-arrays: for pattern index
//    pat and field offset F, the value is at 0x4235b0 + pat*4 + F (int32).
//    Fields used here: +0x48 (kHmAInit, A branch value), +0x80 (kHmADur,
//    A branch limit + next), +0xb8 (kHmCBInit, C branch value), +0xc8
//    (kHmBDur, B/C branch limit + next), +0xd8 (kHmBInit, B branch value).
//  * Teardown (base r3 = filebase[k] = train + 0x1b8, computed as
//    (r7 - r6) + 0x6d0ea0 where 0x6d0ea0 = filebase[0] from the pool):
//    cnt = filebase[0xd4/4], qf = filebase[0x10/4], slot j (j = 0..11) is a
//    pointer word at filebase + 0x14 + 4j. Slot clearing: each slot j is
//    written UNCONDITIONALLY (obj[0x28/4] = 0; slot = 0; NO null check),
//    then `cmp cnt, j+1` + `beq` skips the rest - net effect clears slots
//    0..min(cnt,12)-1. Slot11 is additionally gated by `ittt ne` (cnt != 11).
//  * The teardown falls through to the GATE (0x1b4aba), i.e. processing of
//    the same train continues (it does NOT jump to the next-train increment).
//  * The per-car obj loop re-reads carCount (train + 8) on EVERY iteration
//    (0x1b4d44/0x1b4db6/0x1b4e28) and compares signed (blt); the first
//    __settrainobjlink 4th arg (r3) is: A/C = carCount, B = train + 8 (the
//    32-bit address).
//  * The tail car-chain walk: j starts at 0, is incremented BEFORE the check
//    (0x1b4bae is the first body instruction), the bound (carCount) is
//    re-read only when initLvlTxmTexture is actually called (0x1b4bc2), and
//    the loop condition is signed (blt).
//
// This port is UNBOUND: no forwarder is added to native_ports.h. All global
// slots and callee seams are nullptr/UNBOUND until the host binds them;
// impl_procTrainModel() returns immediately when g_trainBase is null
// (hardening for the unbound environment - the original would fault).
#pragma once

#include <cstddef>
#include <cstdint>

namespace dgf {

namespace proc_train_model_detail {

// ---- Global data slots (UNBOUND: nullptr) -------------------------------
// Original PSP user-space globals (image base 0x8000):
inline uint32_t* g_trainBase = nullptr;    // 0x6d0ce8 _trainsys train[3] (0x2ac stride)
inline int32_t*  g_hmCnt     = nullptr;    // 0x6d15f8 hmCnt[16]  (P)
inline int32_t*  g_hmPat     = nullptr;    // 0x6d1608 hmPat[16]  (S)
inline const int32_t* g_patTable = nullptr; // 0x4235b0 per-pattern table (const)

// ---- Callee seams (UNBOUND: nullptr) -------------------------------------
using SetDistStatusFn = void (*)(void*);                  // 0x1b2d58 __setdiststatus
using LightScaleFn    = void (*)(void*);                  // 0x1b4868 _lightscale
using ProcBriTrainFn  = void (*)(void*);                  // 0x1b2250 procBriTrain
using InitLvlTxmTexFn = void (*)(const void*);            // 0x205920 initLvlTxmTexture
using XfreeNFn        = void (*)(uint32_t*);              // 0x1ad340 XfreeN
using CdCancelFn      = int32_t (*)(int32_t, uint32_t*);  // 0x1acca8 CdCancelQueueFileByID
using SetObjLinkFn    = void (*)(void*, void*, int32_t, uint32_t); // 0x1b2478
using SetTrainAttrFn  = void (*)(void*, int32_t*, void*, int32_t); // 0x1b259c

inline SetDistStatusFn s_setdiststatus = nullptr;
inline LightScaleFn    s_lightscale    = nullptr;
inline ProcBriTrainFn  s_procBriTrain  = nullptr;
inline InitLvlTxmTexFn s_initLvlTxmTexture = nullptr;
inline XfreeNFn        s_XfreeN        = nullptr;
inline CdCancelFn      s_cdCancelQueueFileByID = nullptr;
inline SetObjLinkFn    s_settrainobjlink = nullptr;
inline SetTrainAttrFn  s_settrainattr  = nullptr;

inline void bindProcTrainModelSeams(
    SetDistStatusFn f0, LightScaleFn f1, ProcBriTrainFn f2, InitLvlTxmTexFn f3,
    XfreeNFn f4, CdCancelFn f5, SetObjLinkFn f6, SetTrainAttrFn f7) {
  s_setdiststatus = f0;
  s_lightscale = f1;
  s_procBriTrain = f2;
  s_initLvlTxmTexture = f3;
  s_XfreeN = f4;
  s_cdCancelQueueFileByID = f5;
  s_settrainobjlink = f6;
  s_settrainattr = f7;
}

// ---- Train-record field offsets (train-relative, bytes) ------------------
enum TrainOff : std::size_t {
  K_FLAG      = 0x14,  // 0x1b4b38 (bics r1, r2, #2)
  K_OB_JLINK18 = 0x18, // strge target (A/B/C value write)
  K_CARCOUNT  = 0x8,   // 0x1b4aba/0x1b4b9a/... (all reads feed signed compares)
  K_BRI       = 0x28,  // 0x1b4b92 (cbz; arg = train + 0x28)
  K_MODEL     = 0x2c,  // 0x1b4ada (dispatch)
  K_COUNTDOWN = 0x24,  // 0x1b4aac
  K_FILESEL   = 0x290, // 0x1b4cb6 (CdCancel arg1)
  K_LOADSTATE = 0x294, // 0x1b4abe (cmp #2)
  K_CARARR    = 0x298, // 0x1b4bd2/0x1b4baa/... (car array; XfreeN arg)
};
// filebase[k] = train[k] + 0x1b8 (r7); filebase-relative fields:
enum FileOff : std::size_t {
  K_SLOT0 = 0x14,      // slot j pointer at filebase + 0x14 + 4j (j = 0..11)
  K_CNT   = 0xd4,      // 0x1b4be0 (teardown slot count)
  K_QF    = 0x10,      // 0x1b4cc6 (qf, signed)
};
// Pattern-table field offsets (table + pat*4 + F):
enum PatField : std::size_t {
  K_VAL_A   = 0x48,  // kHmAInit  (A value)
  K_LIM_A   = 0x80,  // kHmADur   (A limit + next)
  K_VAL_C   = 0xb8,  // kHmCBInit (C value)
  K_LIM_BC  = 0xc8,  // kHmBDur   (B/C limit + next)
  K_VAL_B   = 0xd8,  // kHmBInit  (B value)
};
constexpr std::size_t kTrainStride = 0x2ac;  // 0x1b4ac8/0x1b4ace
constexpr std::size_t kCarStride   = 0x60;   // 0x1b4d3c/0x1b4dae/0x1b4e22
constexpr std::size_t kCarChainP   = 0x3c;   // car[0x3c/4] (tail)
constexpr std::size_t kCarChainQ   = 0x8;    // p[8/4] (tail)

// ---- Shared pattern advance (byte-exact) ---------------------------------
// A-advance: 0x1b4b02..0x1b4b2a (limit field +0x80).
// newcnt = cnt + 1; P[i] = newcnt;
// if (newcnt < table[pat*4 + 0x80])            (signed, 0x1b4b12 blt) -> TAIL
// pat3 = pat + 1; S[i] = pat3;
// next = table[pat3*4 + 0x80];
// if (next >= 0) { P[i] = 0; }                 (signed, 0x1b4b24 bge)
// else         { S[i] = 0; P[i] = 0; }         (0x1b4b26 + 0x1b4b80)
inline void aAdvance(int32_t* P_i, int32_t* S_i, int32_t pat, int32_t cnt2,
                     const int32_t* table) {
  const int32_t newcnt = cnt2 + 1;              // 0x1b4b02
  *P_i = newcnt;                                // 0x1b4b0a
  const int32_t limit = table[pat + K_LIM_A / 4]; // 0x1b4b0c
  if (newcnt < limit) return; // 0x1b4b12 (signed, blt)
  const int32_t pat3 = pat + 1;                 // 0x1b4b14
  *S_i = pat3;                                  // 0x1b4b20
  const int32_t next = table[pat3 + K_LIM_A / 4]; // 0x1b4b1c
  if (next >= 0) {                              // 0x1b4b24 (signed)
    *P_i = 0;                                   // 0x1b4b80
  } else {
    *S_i = 0;                                   // 0x1b4b26
    *P_i = 0;                                   // 0x1b4b80
  }
}

// B/C-advance: 0x1b4b5c..0x1b4b80 (limit field +0xc8).
// newcnt = cnt + 1; P[i] = newcnt;
// if (newcnt < table[pat*4 + 0xc8])            (signed, 0x1b4b6c blt) -> TAIL
// pat3 = pat + 1; S[i] = pat3;
// next = table[pat3*4 + 0xc8];
// if (next >= 0) { P[i] = 0; }                 (0x1b4b7c/0x1b4b7e: else path)
// else         { S[i] = 0; P[i] = 0; }         (0x1b4b7e blt -> 0x1b4b26)
inline void bAdvance(int32_t* P_i, int32_t* S_i, int32_t pat, int32_t cnt2,
                     const int32_t* table) {
  const int32_t newcnt = cnt2 + 1;              // 0x1b4b5c
  *P_i = newcnt;                                // 0x1b4b64
  const int32_t limit = table[pat + K_LIM_BC / 4]; // 0x1b4b66
  if (newcnt < limit) return; // 0x1b4b6c (signed, blt)
  const int32_t pat3 = pat + 1;                 // 0x1b4b6e
  *S_i = pat3;                                  // 0x1b4b7a
  const int32_t next = table[pat3 + K_LIM_BC / 4]; // 0x1b4b78
  if (next < 0) {                               // 0x1b4b7e (signed)
    *S_i = 0;                                   // 0x1b4b26
    *P_i = 0;                                   // 0x1b4b80
  } else {
    *P_i = 0;                                   // 0x1b4b80
  }
}

// ---- Per-car init loop (3 copies: 0x1b4d1c / 0x1b4d8e / 0x1b4e00) --------
// firstR3 = the r3 value at the FIRST __settrainobjlink call:
//   A/C branches: carCount; B branch: the 32-bit address train + 8.
// Every iteration: objlink(train, car, j, r3), attr(train, train+8, car, j),
// j++, diststatus(train), car += 0x60, lightscale(train), r3 = re-read
// train[8] (0x1b4d44/0x1b4db6/0x1b4e28); loop while j < r3 (signed, blt).
inline void objLoop(uint32_t* train, uint32_t firstR3) {
  int32_t j = 0;
  uint32_t* car =
      reinterpret_cast<uint32_t*>(train[TrainOff::K_CARARR / 4]); // 0x1b4b9c/0x1b4cee
  uint32_t* attrArg1 = train + 0x8 / 4;         // r6 = train + 8 (address)
  uint32_t r3 = firstR3;
  for (;;) {
    if (s_settrainobjlink)
      s_settrainobjlink(train, car, j, r3);     // 0x1b4d22/0x1b4d94/0x1b4e08
    if (s_settrainattr)
      s_settrainattr(train, reinterpret_cast<int32_t*>(attrArg1), car, j);
    j += 1;                                     // 0x1b4d34/0x1b4da6/0x1b4e1a
    if (s_setdiststatus) s_setdiststatus(train); // 0x1b4d36/0x1b4da8/0x1b4e1c
    car += kCarStride / 4;                      // 0x1b4d3c/0x1b4dae/0x1b4e22
    if (s_lightscale) s_lightscale(train);       // 0x1b4d3e/0x1b4db0/0x1b4e24
    r3 = train[TrainOff::K_CARCOUNT / 4];       // re-read
    if (j < static_cast<int32_t>(r3)) continue; // 0x1b4d46/0x1b4db8/0x1b4e2c (signed)
    break;
  }
}

} // namespace proc_train_model_detail

// ---- Entry point ----------------------------------------------------------
// Byte-exact port of procTrainModel (0x1b4a8c). UNBOUND: returns immediately
// when g_trainBase is null (hardening); all seam calls are guarded.
inline void impl_procTrainModel() {
  using namespace proc_train_model_detail;
  const uint32_t* const tb = g_trainBase;
  if (tb == nullptr) return; // UNBOUND hardening (original would fault)
  const int32_t* const P = g_hmCnt;     // 0x6d15f8
  const int32_t* const S = g_hmPat;     // 0x6d1608
  const int32_t* const table = g_patTable; // 0x4235b0

  for (int i = 0; i != 0xc; i += 4) {          // 0x1b4aac / 0x1b4ac6 (3 iters)
    uint32_t* const train =
        const_cast<uint32_t*>(tb) + (i / 4) * (kTrainStride / 4); // r4 (stride 0x2ac)
    uint32_t* const fbase = train + 0x1b8 / 4;             // r7 (filebase[k])
    int32_t* const P_i = const_cast<int32_t*>(P) + i / 4;
    int32_t* const S_i = const_cast<int32_t*>(S) + i / 4;

    // ---- countdown / teardown (0x1b4aac..0x1b4cd8) ----
    int32_t cd = static_cast<int32_t>(train[TrainOff::K_COUNTDOWN / 4]);
    if (cd != 0) {
      cd -= 1;
      train[TrainOff::K_COUNTDOWN / 4] = static_cast<uint32_t>(cd);
      if (cd <= 0) {                            // 0x1b4ab6 (signed)
        if (s_XfreeN)
          s_XfreeN(train + TrainOff::K_CARARR / 4); // 0x1b4bd6
        const int32_t cnt = static_cast<int32_t>(fbase[FileOff::K_CNT / 4]);
        if (cnt > 0) {                          // 0x1b4be4 (signed)
          // 12 unrolled slot clears (0x1b4be8..0x1b4cba): each slot j is
          // written UNCONDITIONALLY (obj[0x28/4] = 0; slot = 0 - there is no
          // null check; a zero slot faults exactly as in the original), then
          // `cmp cnt, j+1` + `beq` skips the remaining slots. Slot11 is
          // additionally gated by `ittt ne` (cnt != 11). Net effect: clear
          // slots 0..min(cnt,12)-1 (slot j at filebase + 0x14 + 4j).
          const int n = (cnt < 12) ? cnt : 12;
          for (int j = 0; j < n; ++j) {
            uint32_t* const sl = fbase + FileOff::K_SLOT0 / 4 + j;
            uint32_t* const h = reinterpret_cast<uint32_t*>(*sl);
            h[0x28 / 4] = 0;                    // str fp, [r0, #0x28]
            *sl = 0;                            // str fp, [r1]
          }
        }
        const int32_t qf = static_cast<int32_t>(fbase[FileOff::K_QF / 4]);
        if (qf > 0) {                           // 0x1b4cc6 (signed)
          if (s_cdCancelQueueFileByID)
            (void)s_cdCancelQueueFileByID(
                static_cast<int32_t>(train[TrainOff::K_FILESEL / 4]),
                train + 0x1bc / 4); // 0x1b4ccc (arg2 = train + 0x1bc). The
                                    // original also holds r2 = (cnt <= 11) ?
                                    // cnt : (fbase + 0x40) live at the call;
                                    // the callee (0x1acca8, 2 args per the
                                    // verified disassembly) does not consume it.
        }
        train[TrainOff::K_COUNTDOWN / 4] = 0;   // 0x1b4cd6
        // fall through to the gate (0x1b4cd8 -> 0x1b4aba): this train is
        // still processed in this pass (NOT "next").
      }
    }

    // ---- gate (0x1b4aba) ----
    const int32_t carCount = static_cast<int32_t>(train[TrainOff::K_CARCOUNT / 4]);
    if (carCount == 0) continue;                // 0x1b4abc cbz -> next
    const uint32_t loadState = train[TrainOff::K_LOADSTATE / 4];
    if (loadState != 2) continue;               // 0x1b4ac4 beq else next

    // ---- dispatch (0x1b4ada) ----
    const int32_t model = static_cast<int32_t>(train[TrainOff::K_MODEL / 4]);
    int branch; // 0 = tail, 1 = A, 2 = flag test
    if (model > 0x45) {                         // 0x1b4ade (signed)
      if (model == 0x9c) branch = 1;            // 0x1b4b2e
      else if (model < 0x9c) branch = 0;        // 0x1b4b30 (signed)
      else if (static_cast<uint32_t>(model - 0xa1) > 2u) branch = 0; // 0x1b4b36
      else branch = 2;                          // model in [0xa1, 0xa3]
    } else {
      if (model >= 0x43) branch = 2;            // 0x1b4ae2 (signed)
      else if (model != 0x3e) branch = 0;       // 0x1b4ae6
      else branch = 1;                          // model == 0x3e
    }

    if (branch == 1) {
      // ---- A branch (0x1b4ae8) ----
      int32_t cnt = *P_i;
      int32_t pat;
      if (cnt == 0) {                           // 0x1b4aee beq -> 0x1b4dcc
        pat = *S_i;                             // 0x1b4dde
        const int32_t value = table[pat + K_VAL_A / 4]; // 0x1b4de6 (+0x48)
        if (value >= 0)
          train[TrainOff::K_OB_JLINK18 / 4] = static_cast<uint32_t>(value); // 0x1b4dec
        if (carCount > 0) {                     // 0x1b4df0 (signed)
          objLoop(train, static_cast<uint32_t>(carCount)); // 0x1b4e00 (first r3)
          cnt = *P_i;                           // re-read (0x1b4e34)
          pat = *S_i;                           // re-read (0x1b4e38)
        } else {
          cnt = 0;                              // 0x1b4e40 (r2 = 0)
        }
      } else {
        pat = *S_i;                             // 0x1b4afa
      }
      aAdvance(P_i, S_i, pat, cnt, table);      // 0x1b4b02
    } else if (branch == 2) {
      // ---- flag test (0x1b4b38) ----
      const uint32_t flag = train[TrainOff::K_FLAG / 4];
      if ((flag & ~2u) != 0) {
        // ---- B branch (0x1b4cda) ----
        int32_t cnt = *P_i;
        int32_t pat;
        if (cnt != 0) {                         // 0x1b4cde bne -> 0x1b4b4c
          pat = *S_i;                           // 0x1b4b50
        } else {
          pat = *S_i;                           // 0x1b4cf2
          const int32_t value = table[pat + K_VAL_B / 4]; // 0x1b4cfa (+0xd8)
          if (value >= 0)
            train[TrainOff::K_OB_JLINK18 / 4] = static_cast<uint32_t>(value); // 0x1b4d04
          if (carCount > 0) {                   // 0x1b4d08 (signed)
            // first r3 = the 32-bit address train + 8 (0x1b4d10/0x1b4d16)
            objLoop(train, static_cast<uint32_t>(
                reinterpret_cast<uintptr_t>(train) + 8));
            cnt = *P_i;                         // re-read (0x1b4d4e)
            pat = *S_i;                         // re-read (0x1b4d5c)
          } else {
            cnt = 0;                            // 0x1b4e3c
          }
        }
        bAdvance(P_i, S_i, pat, cnt, table);    // 0x1b4b5c
      } else {
        // ---- C branch (0x1b4b42) ----
        int32_t cnt = *P_i;
        int32_t pat;
        if (cnt != 0) {                         // 0x1b4b48 beq -> else
          pat = *S_i;                           // 0x1b4b50 (shared with B)
        } else {
          pat = *S_i;                           // 0x1b4d5c
          const int32_t value = table[pat + K_VAL_C / 4]; // 0x1b4d6a (+0xb8)
          if (value >= 0)
            train[TrainOff::K_OB_JLINK18 / 4] = static_cast<uint32_t>(value); // 0x1b4d72
          if (carCount > 0) {                   // 0x1b4d78 (signed)
            objLoop(train, static_cast<uint32_t>(carCount)); // 0x1b4d8e (first r3)
            cnt = *P_i;                         // re-read (shared 0x1b4d4e)
            pat = *S_i;                         // re-read (shared 0x1b4d5c)
          } else {
            cnt = 0;                            // 0x1b4e3c
          }
        }
        bAdvance(P_i, S_i, pat, cnt, table);    // 0x1b4b5c (shared)
      }
    }

    // ---- shared tail (0x1b4b86) ----
    if (s_setdiststatus) s_setdiststatus(train); // 0x1b4b86
    if (s_lightscale) s_lightscale(train);       // 0x1b4b8e
    const uint32_t bri = train[TrainOff::K_BRI / 4];
    if (bri != 0) {                             // 0x1b4b94 cbz
      if (s_procBriTrain) s_procBriTrain(reinterpret_cast<void*>(bri)); // 0x1b4b96 (arg = value)
    }
    int32_t cc = static_cast<int32_t>(train[TrainOff::K_CARCOUNT / 4]);
    if (cc <= 0) continue;                      // 0x1b4ba2 (signed) -> next
    uint32_t j = 0;                             // 0x1b4ba6
    uint32_t* car =
        reinterpret_cast<uint32_t*>(train[TrainOff::K_CARARR / 4]); // 0x1b4b9c
    int32_t bound = cc;                          // sb vs r2, signed
    for (;;) {
      j += 1;                                   // 0x1b4bae (first body instr)
      if (car != nullptr) {                     // 0x1b4bb2
        const uint32_t* p = car + kCarChainP / 4;
        const uint32_t pv = *p;                 // 0x1b4bb4
        if (pv != 0) {
          const uint32_t* q = reinterpret_cast<const uint32_t*>(pv);
          const uint32_t qv = q[kCarChainQ / 4]; // 0x1b4bb8
          if (qv != 0) {                        // 0x1b4bbc
            if (s_initLvlTxmTexture)
              s_initLvlTxmTexture(reinterpret_cast<const void*>(qv)); // 0x1b4bbe (arg = q value)
            bound = static_cast<int32_t>(train[TrainOff::K_CARCOUNT / 4]); // re-read 0x1b4bc2
          }
        }
      }
      if (static_cast<int32_t>(j) < bound) {     // 0x1b4bc6/0x1b4bcc (signed, blt)
        car += kCarStride / 4;                  // 0x1b4bc8
        continue;
      }
      break;
    }
    continue;                                   // 0x1b4bce -> next train
  }
}

} // namespace dgf
