// src/graphics/test_nor_process.h - byte-exact port of testNorProcess
// (0x213255), the "normal test" camera/look-at driver: a one-time init
// (WgpEntry(-1,0,6) + HwgpMain claim, InitMainGame/BgInitWork/BgReadData/
// CdSyncRead/BgSetData, the three slot lazy-chk/reset checks, the float
// seed) and a per-frame body (slot re-checks, the four inkey axis bytes ->
// float deltas with deadzones, the denkey[0x2c] bit 2/3 plusz nudge, the
// double-rotated look-at camera (RotX(plusz+acc_dc) then RotY(acc_e0)), the
// __setbgcamerapos row-0 overwrite, the 0.45-lerp of the eye/lookAt pair,
// WinSetView + WinAddPacketDBCommonInfo + BgRend + ttDelayTask(1)).
//
// Source of truth: Ghidra program `dgf` - testNorProcess @ 0x213255 (Thumb;
// the disassembly lists the entry at 0x213254, 260 instructions, body to
// 0x21357e, 810 bytes + the 56-byte literal pool at 0x213580-0x2135b7).
// Raw disassembly (GROUND TRUTH), verified instruction-by-instruction:
//
//   ; ── prologue / init (once) ────────────────────────────────────────────
//   00213254: push {r4,r5,r6,r7,r8,lr}
//   00213258: movs r1, #0x0             ; WgpEntry arg1 = 0
//   0021325a: movs r2, #0x6             ; WgpEntry arg2 = 6
//   0021325c: vpush {d8,d9,d10}         ; save s16..s21 (the 5 float consts)
//   00213260: mov.w r0, #0xffffffff     ; WgpEntry arg0 = -1
//   00213264: sub sp, #0x70             ; frame: vec@sp, mat1@sp+0x10, mat2@sp+0x40
//   00213266: bl 0x002244b0             ; WgpEntry(-1, 0, 6) -> r0 = WgpSlot*
//   0021326a: ldr r3, [r0,#0x0]         ; r3 = *WgpSlot (the H_WINGROUP)
//   0021326c: movw r6, #0x5a4           ; r6 = 0x6f05a4 (HwgpMain)
//   00213270: movw r4, #0x388           ; r4 = 0x6f0388 (the state block)
//   00213274: movt r6, #0x6f
//   00213278: movt r4, #0x6f
//   0021327c: str r3, [r6,#0x0]         ; HwgpMain = *WgpSlot          (1st)
//   0021327e: str r0, [r4,#0x4]         ; state.wgpAddr = WgpSlot      (2nd)
//   00213280: bl 0x001e1900             ; InitMainGame()
//   00213284: bl 0x001a50a0             ; BgInitWork()
//   00213288: bl 0x001a5220             ; BgReadData()
//   0021328c: bl 0x001ad198             ; CdSyncRead()
//   00213290: bl 0x001a5200             ; BgSetData()
//   ; -- the three slot lazy chk/reset checks (A->B->C cascade) --
//   00213294: ldr r3, [r4,#0x8]         ; A = state.slotA (0x6f0390)
//   00213296: lsls r5, r3, #0x1f        ; N = A bit 30
//   00213298: bpl.w 0x0021353e          ; A valid -> A-handler
//   0021329c: ldr r3, [r4,#0xc]         ; B = state.slotB (0x6f0394)
//   0021329e: lsls r0, r3, #0x1f
//   002132a0: bpl.w 0x0021356a          ; B valid -> B-handler
//   002132a4: ldr r3, [r4,#0x10]        ; C = state.slotC (0x6f0398)
//   002132a6: lsls r1, r3, #0x1f
//   002132a8: bpl.w 0x00213556          ; C valid -> C-handler
//   ; -- float seed (5 stores, this order) --
//   002132ac: movw r5, #0x67d8          ; r5 = 0x6167d8 (the float block)
//   002132b0: movw r0, #0xf5c3
//   002132b4: movs r1, #0x0
//   002132b6: movt r5, #0x61
//   002132ba: movw r8, #0x1b20          ; r8 = 0x6d1b20 (denkeyP)
//   002132be: movw r7, #0x18c8          ; r7 = 0x6d18c8 (inkeyP)
//   002132c2: movt r0, #0x3f48          ; r0 = 0x3f48f5c3 (0.785f)
//   002132c6: movs r2, #0x0
//   002132c8: mov.w lr, #0xbf000000     ; lr = -0.5f (temp)
//   002132cc: movt r1, #0x41c8          ; r1 = 0x41c80000 (25.0f)
//   002132d0: movs r3, #0x0
//   002132d2: vldr.32 s19, [pc,#0x2ac]  ; s19 = [0x213580] = 0.0001953125f
//   002132d6: vldr.32 s18, [pc,#0x2ac]  ; s18 = [0x213584] = 0.025f
//   002132da: movt r8, #0x6d
//   002132de: vldr.32 s21, [pc,#0x2a8]  ; s21 = [0x213588] = 0.003125f
//   002132e2: movt r7, #0x6d
//   002132e6: vldr.32 s20, [pc,#0x2a4]  ; s20 = [0x21358c] = 0.4f
//   002132ea: vldr.32 s16, [pc,#0x2a4]  ; s16 = [0x213590] = 0.45f
//   002132ee: str.w lr, [r5,#0x4]       ; fl.accDc = -0.5f             (1st)
//   002132f2: str r0, [r5,#0x8]         ; fl.accE0 = 0.785f            (2nd)
//   002132f4: str r1, [r5,#0x0]         ; fl.ldef  = 25.0f             (3rd)
//   002132f6: str r2, [r4,#0x14]        ; st.plusz = 0.0f              (4th)
//   002132f8: str r3, [r4,#0x18]        ; st.trno  = 0                 (5th)
//   002132fa: b 0x00213486              ; -> loop head
//
//   ; ── per-frame body (the infinite loop, 0x213486..0x213484 fall-through)
//   ; -- slot re-checks (A->B->C cascade, same logic as the prologue) --
//   00213486: ldr r3, [r4,#0x8]         ; A = state.slotA
//   00213488: lsls r2, r3, #0x1f        ; N = A bit 30
//   0021348a: bpl 0x0021352c            ; A valid -> A-handler
//   0021348c: ldr r3, [r4,#0xc]         ; B = state.slotB
//   0021348e: lsls r3, r3, #0x1f
//   00213490: bpl 0x00213504            ; B valid -> B-handler
//   00213492: ldr r3, [r4,#0x10]        ; C = state.slotC
//   00213494: lsls r0, r3, #0x1f
//   00213496: bpl 0x0021351a            ; C valid -> C-handler
//   ; -- input reads (Y, denkey word, X, [C on the X-deadzone path], Z) --
//   00213498: ldr r3, [r7,#0x0]         ; r3 = inkeyP
//   0021349a: ldr.w r2, [r8,#0x0]       ; r2 = denkeyP
//   0021349e: ldrb.w r1, [r3,#0x7f]     ; r1 = Y = inkey[0x7f]
//   002134a2: ldr r2, [r2,#0x2c]        ; r2 = denkey[0x2c]
//   002134a4: sub.w r0, r1, #0x80
//   002134a8: cmp r0, #0
//   002134aa: it lt
//   002134ac: rsb.lt r0, r0, #0         ; r0 = |Y - 0x80|
//   002134ae: cmp r0, #0x31
//   002134b0: itee le
//   002134b2: vldr.le.32 s11, [pc,#0xe0] ; s11 = 0.0f   (|Y-128| <= 0x31)
//   002134b6: vmov.gt s14, r1           ; s14 = Y
//   002134ba: vcvt.gt.f32.s32 s15, s14  ; s15 = (float)Y
//   002134be: ldrb.w r1, [r3,#0x7e]     ; r1 = X = inkey[0x7e]
//   002134c2: it gt
//   002134c4: vmov.gt.f32 s11, s18      ; s11 = 0.025f
//   002134c8: sub.w r0, r1, #0x80
//   002134cc: it gt
//   002134ce: vnmls.gt.f32 s11, s15, s19 ; s11 = 0.025f - (float)Y*k1 (FUSED)
//   002134d2: cmp r0, #0
//   002134d4: it lt
//   002134d6: rsb.lt r0, r0, #0         ; r0 = |X - 0x80|
//   002134d8: cmp r0, #0x31
//   002134da: ble.w 0x002132fc          ; |X-128| <= 0x31 -> C check
//   002134de: vmov s14, r1              ; s14 = X (or C, via 0x21330c)
//   002134e2: vcvt.f32.s32 s15, s14     ; s15 = (float)X
//   002134e6: vmov.f32 s10, s18         ; s10 = 0.025f
//   002134ea: vnmls.f32 s10, s15, s19    ; s10 = 0.025f - (float)X*k1 (FUSED)
//   002134ee: b 0x00213314              ; -> Z block (X was out of deadzone)
//   002132fc: ldrb.w r1, [r3,#0x7c]     ; r1 = C = inkey[0x7c]  (X deadzone)
//   00213300: sub.w r0, r1, #0x80
//   00213304: cmp r0, #0
//   00213306: it lt
//   00213308: rsb.lt r0, r0, #0         ; r0 = |C - 0x80|
//   0021330a: cmp r0, #0x31
//   0021330c: bgt.w 0x002134de          ; |C-128| > 0x31 -> s10 = 0.025f-(float)C*k1
//   00213310: vldr.32 s10, [pc,#0x280]  ; s10 = 0.0f   (X and C both deadzone)
//   ; -- Z block + the two accumulators + the denkey plusz nudge --
//   00213314: ldrb.w r3, [r3,#0x7d]     ; r3 = Z = inkey[0x7d]
//   00213318: vldr.32 s13, [r5,#0x4]    ; s13 = fl.accDc
//   0021331c: ldr r0, [0x213598]        ; r0 = 0x6167dc (&fl.accDc)
//   0021331e: sub.w r1, r3, #0x80
//   00213322: cmp r1, #0
//   00213324: it lt
//   00213326: rsb.lt r1, r1, #0         ; r1 = |Z - 0x80|
//   00213328: vadd.f32 s13, s11, s13    ; s13 = accDc + s11 (Y delta)
//   0021332c: cmp r1, #0x31
//   0021332e: iteee le
//   00213330: vldr.le.32 s12, [pc,#0x260] ; s12 = 0.0f  (|Z-128| <= 0x31)
//   00213334: vmov.gt s14, r3           ; s14 = Z
//   00213338: vcvt.gt.f32.s32 s15, s14  ; s15 = (float)Z
//   0021333c: vmov.gt.f32 s12, s20      ; s12 = 0.4f
//   00213340: vstr.32 s13, [r5,#0x4]    ; fl.accDc = accDc + s11      (STORE)
//   00213344: it gt
//   00213346: vnmls.gt.f32 s12, s15, s21 ; s12 = 0.4f - (float)Z*k2 (FUSED)
//   0021334a: lsls r1, r2, #0x1d        ; N = denkey[0x2c] bit 2 (<<29)
//   0021334c: itttt mi
//   0021334e: vldr.mi.32 s14, [r4,#0x14] ; s14 = plusz
//   00213352: vmov.mi.f32 s15, 0x3e800000 ; s15 = 0.25f
//   00213356: vadd.mi.f32 s15, s14, s15  ; s15 = plusz + 0.25f
//   0021335a: vstr.mi.32 s15, [r4,#0x14] ; st.plusz += 0.25f          (STORE)
//   0021335e: lsls r2, r2, #0x1c        ; N = denkey[0x2c] bit 3 (<<28)
//   00213360: ittt mi
//   00213362: vldr.mi.32 s14, [r4,#0x14]
//   00213366: vmov.mi.f32 s15, 0x3e800000
//   0021336a: vsub.mi.f32 s15, s14, s15  ; s15 = plusz - 0.25f
//   0021336e: vldr.32 s14, [r5,#0x8]    ; s14 = fl.accE0
//   00213372: it mi
//   00213374: vstr.mi.32 s15, [r4,#0x14] ; st.plusz -= 0.25f          (STORE)
//   00213378: vldr.32 s15, [r5]         ; s15 = fl.ldef
//   0021337c: vadd.f32 s14, s10, s14    ; s14 = accE0 + s10 (X/C delta)
//   00213380: vadd.f32 s15, s12, s15    ; s15 = ldef + s12 (Z delta)
//   00213384: vstr.32 s14, [r5,#0x8]    ; fl.accE0 = accE0 + s10       (STORE)
//   00213388: vstr.32 s15, [r5]         ; fl.ldef  = ldef + s12        (STORE)
//   0021338c: bl 0x001b1c44             ; rotateInfinity(&fl.accDc)
//   00213390: ldr r0, [0x21359c]        ; r0 = 0x6167e0 (&fl.accE0)
//   00213392: bl 0x001b1c44             ; rotateInfinity(&fl.accE0)
//   ; -- the camera block --
//   00213396: ldr r3, [r4,#0x1c]        ; r3 = st.distPtr (0x6f03a4)
//   00213398: ldr r1, [r5,#0x10]        ; r1 = fl.datE8
//   0021339a: ldr r2, [r5,#0x14]        ; r2 = fl.datEc
//   0021339c: ldr r0, [r5,#0xc]         ; r0 = fl.datE4
//   0021339e: lsls r3, r3, #0x1f        ; N = distPtr bit 30
//   002133a0: str r1, [sp,#0x4]         ; (dead) vec.y = datE8
//   002133a2: str r2, [sp,#0x8]         ; (dead) vec.z = datEc
//   002133a4: str r0, [sp,#0x0]         ; (dead) vec.x = datE4
//   002133a6: vldr.32 s17, [r4,#0x14]   ; s17 = st.plusz
//   002133aa: bpl.w 0x002134f0          ; distPtr valid -> dist chk/reset
//   002134f0: ldr r0, [0x2135a8]        ; r0 = 0x6f03a4 (&st.distPtr)
//   002134f2: blx 0x0017bb64            ; chk(&st.distPtr)
//   002134f6: cmp r0, #0
//   002134f8: beq.w 0x2133ae            ; chk == 0 -> skip reset
//   002134fc: ldr r0, [0x2135a8]
//   002134fe: blx 0x0017bda8            ; reset(&st.distPtr)
//   00213502: b 0x2133ae
//   002133ae: ldr r3, [r5,#0x0]         ; r3 = fl.ldef
//   002133b0: add r0, sp,#0x10          ; r0 = &mat1
//   002133b2: str r3, [r4,#0x28]        ; stateVec[2] = fl.ldef (ldef slot)
//   002133b4: bl 0x00199254             ; sceVu0UnitMatrix(mat1)
//   002133b8: vldr.32 s0, [r5,#0x4]     ; s0 = fl.accDc
//   002133bc: add r0, sp,#0x40          ; r0 = &mat2
//   002133be: add r1, sp,#0x10          ; r1 = &mat1
//   002133c0: vadd.f32 s0, s17, s0      ; s0 = plusz + accDc (RotX angle)
//   002133c4: bl 0x001994b4             ; sceVu0RotMatrixX(s0, mat2, mat1)
//   002133c8: add r0, sp,#0x10          ; r0 = &mat1
//   002133ca: add r1, sp,#0x40          ; r1 = &mat2
//   002133cc: vldr.32 s0, [r5,#0x8]     ; s0 = fl.accE0
//   002133d0: bl 0x00199514             ; sceVu0RotMatrixY(s0, mat1, mat2)
//   002133d4: ldr r2, [0x2135a0]        ; r2 = 0x6f03a8 (&st.stateVec)
//   002133d6: mov r0, sp                ; r0 = &vec
//   002133d8: add r1, sp,#0x10          ; r1 = &mat1
//   002133da: bl 0x001991e8             ; sceVu0ApplyMatrix(vec, mat1, st.stateVec)
//   002133de: add r1, sp,#0x10          ; r1 = &mat1
//   002133e0: add r0, sp,#0x40          ; r0 = &mat2
//   002133e2: bl 0x00213200             ; __setbgcamerapos(mat2, mat1)
//   ; -- the 0.45 lerp of POS/LPOS toward the two matrices' row 0 --
//   002133e6: vldr.32 s10, [r4,#0x30]   ; s10 = st.pos[0]
//   002133ea: vldr.32 s11, [r4,#0x40]   ; s11 = st.lpos[0]
//   002133ee: vldr.32 s12, [r4,#0x34]   ; s12 = st.pos[1]
//   002133f2: vldr.32 s13, [r4,#0x44]   ; s13 = st.lpos[1]
//   002133f6: vldr.32 s14, [r4,#0x38]   ; s14 = st.pos[2]
//   002133fa: vldr.32 s15, [r4,#0x48]   ; s15 = st.lpos[2]
//   002133fe: vldr.32 s4, [sp,#0x10]    ; s4 = mat1.m[0][0]
//   00213402: vldr.32 s5, [sp,#0x40]    ; s5 = mat2.m[0][0]
//   00213406: vldr.32 s6, [sp,#0x14]    ; s6 = mat1.m[0][1]
//   0021340a: vldr.32 s7, [sp,#0x44]    ; s7 = mat2.m[0][1]
//   0021340e: vldr.32 s8, [sp,#0x18]    ; s8 = mat1.m[0][2]
//   00213412: vldr.32 s9, [sp,#0x48]    ; s9 = mat2.m[0][2]
//   00213416: vsub.f32 s4, s4, s10      ; s4 = mat1[0] - pos[0]
//   0021341a: vsub.f32 s5, s5, s11      ; s5 = mat2[0] - lpos[0]
//   0021341e: vsub.f32 s6, s6, s12      ; s6 = mat1[1] - pos[1]
//   00213422: vsub.f32 s7, s7, s13      ; s7 = mat2[1] - lpos[1]
//   00213426: vsub.f32 s8, s8, s14      ; s8 = mat1[2] - pos[2]
//   0021342a: vsub.f32 s9, s9, s15      ; s9 = mat2[2] - lpos[2]
//   0021342e: vmla.f32 s10, s4, s16     ; pos[0]  += (mat1[0]-pos[0])*0.45 (FUSED)
//   00213432: vmla.f32 s11, s5, s16     ; lpos[0] += (mat2[0]-lpos[0])*0.45
//   00213436: vmla.f32 s12, s6, s16     ; pos[1]  += (mat1[1]-pos[1])*0.45
//   0021343a: vmla.f32 s13, s7, s16     ; lpos[1] += (mat2[1]-lpos[1])*0.45
//   0021343e: vmla.f32 s14, s8, s16     ; pos[2]  += (mat1[2]-pos[2])*0.45
//   00213442: vmla.f32 s15, s9, s16     ; lpos[2] += (mat2[2]-lpos[2])*0.45
//   00213446: ldr r0, [r6,#0x0]         ; r0 = HwgpMain
//   00213448: vstr.32 s10, [r4,#0x30]   ; st.pos[0]  = s10   (STORE)
//   0021344c: vstr.32 s11, [r4,#0x40]   ; st.lpos[0] = s11
//   00213450: vstr.32 s12, [r4,#0x34]   ; st.pos[1]  = s12
//   00213454: vstr.32 s13, [r4,#0x44]   ; st.lpos[1] = s13
//   00213458: vstr.32 s14, [r4,#0x38]   ; st.pos[2]  = s14
//   0021345c: vstr.32 s15, [r4,#0x48]   ; st.lpos[2] = s15
//   00213460: bl 0x00196e1c             ; win = WgpGetWin0(HwgpMain)
//   00213464: ldr r1, [0x2135a4]        ; r1 = 0x6f03b8 (&st.pos)
//   00213466: vldr.32 s0, [pc,#0x12c]   ; s0 = 0.0f (the roll)
//   0021346a: add.w r2, r1, #0x10       ; r2 = 0x6f03c8 (&st.lpos)
//   0021346e: bl 0x00196644             ; WinSetView(win, &st.pos, &st.lpos, 0.0f)
//   00213472: ldr r0, [r6,#0x0]         ; r0 = HwgpMain (AGAIN)
//   00213474: bl 0x00196e1c             ; win = WgpGetWin0(HwgpMain)
//   00213478: bl 0x001962a4             ; WinAddPacketDBCommonInfo(win)
//   0021347c: bl 0x001a53b4             ; BgRend()
//   00213480: movs r0, #0x1
//   00213482: bl 0x00198e1c             ; ttDelayTask(1)
//   (falls through to 0x213486 = the loop head: the infinite loop)
//
//   ; ── the slot chk/reset handlers (shared by prologue + loop) ───────────
//   0021352c: ldr r0, [0x2135b4]        ; r0 = 0x6f0390 (&st.slotA)  [loop A]
//   0021352e: blx 0x0017bb64            ; chk(&st.slotA)
//   00213532: cmp r0, #0
//   00213534: beq 0x0021348c            ; chk == 0 -> skip reset
//   00213536: ldr r0, [0x2135b4]
//   00213538: blx 0x0017bda8            ; reset(&st.slotA)
//   0021353c: b 0x21348c                ; -> B check
//   0021353e: add.w r0, r4, #0x8        ; r0 = 0x6f0390            [prologue A]
//   00213542: blx 0x0017bb64            ; chk(&st.slotA)
//   00213546: cmp r0, #0
//   00213548: beq.w 0x0021329c          ; chk == 0 -> skip reset
//   0021354c: add.w r0, r4, #0x8
//   00213550: blx 0x0017bda8            ; reset(&st.slotA)
//   00213554: b 0x21329c                ; -> B check
//   00213504: ldr r0, [0x2135ac]        ; r0 = 0x6f0394 (&st.slotB)  [loop B]
//   00213506: blx 0x0017bb64            ; chk(&st.slotB)
//   0021350a: cmp r0, #0
//   0021350c: beq 0x213492              ; chk == 0 -> skip reset
//   0021350e: ldr r0, [0x2135ac]
//   00213510: blx 0x0017bda8            ; reset(&st.slotB)
//   00213514: ldr r3, [r4,#0x10]        ; C = state.slotC (reloaded)
//   00213516: lsls r0, r3, #0x1f
//   00213518: bmi 0x00213498            ; C invalid -> input
//   0021351a: ldr r0, [0x2135b0]        ; r0 = 0x6f0398 (&st.slotC)  [loop C]
//   0021351c: blx 0x0017bb64            ; chk(&st.slotC)
//   00213520: cmp r0, #0
//   00213522: beq 0x213498              ; chk == 0 -> skip reset
//   00213524: ldr r0, [0x2135b0]
//   00213526: blx 0x0017bda8            ; reset(&st.slotC)
//   0021352a: b 0x213498                ; -> input
//   00213556: ldr r0, [0x2135b0]        ; r0 = 0x6f0398            [prologue C]
//   00213558: blx 0x0017bb64            ; chk(&st.slotC)
//   0021355c: cmp r0, #0
//   0021355e: beq.w 0x002132ac          ; chk == 0 -> skip reset
//   00213562: ldr r0, [0x2135b0]
//   00213564: blx 0x0017bda8            ; reset(&st.slotC)
//   00213568: b 0x2132ac                ; -> float seed
//   0021356a: ldr r0, [0x2135ac]        ; r0 = 0x6f0394            [prologue B]
//   0021356c: blx 0x0017bb64            ; chk(&st.slotB)
//   00213570: cmp r0, #0
//   00213572: beq.w 0x002132a4          ; chk == 0 -> skip reset
//   00213576: ldr r0, [0x2135ac]
//   00213578: blx 0x0017bda8            ; reset(&st.slotB)
//   0021357c: b 0x2132a4                ; -> C check
//
// The __setbgcamerapos clone (0x213200, 30 instr, the `bl 0x213200` callee) -
// ported as the file-static setBgCamHelper below:
//
//   00213200: push {r4,r5,r6,lr}
//   00213202: movw r4, #0x388           ; r4 = 0x6f0388 (state base)
//   00213206: movt r4, #0x6f
//   0021320a: mov r5, r0                ; r5 = mat2 (arg0)
//   0021320c: mov r6, r1                ; r6 = mat1 (arg1)
//   0021320e: ldr r3, [r4,#0x0]         ; r3 = state.guard
//   00213210: lsls r3, r3, #0x1f        ; N = guard bit 30
//   00213212: bpl 0x00213240            ; guard valid -> chk
//   00213240: mov r0, r4                ; r0 = 0x6f0388 (state base)
//   00213242: blx 0x0017bb64            ; chk(0x6f0388)
//   00213246: cmp r0, #0
//   00213248: beq 0x00213214            ; chk == 0 -> skip reset
//   0021324a: mov r0, r4
//   0021324c: blx 0x0017bda8            ; reset(0x6f0388)
//   00213250: b 0x213214
//   00213214: movw r3, #0x67d8          ; r3 = 0x6167d8 (float block)
//   00213218: movs r2, #0x0             ; r2 = 0
//   0021321a: movt r3, #0x61
//   0021321e: str r2, [r5,#0x0]         ; mat2.m[0][0] = 0.0f       (1st)
//   00213220: ldr r1, [r3,#0xc]         ; r1 = fl.datE4
//   00213222: vmov.f32 s15, 0x40000000  ; s15 = 2.0f
//   00213226: str r1, [r6,#0x0]         ; mat1.m[0][0] = datE4      (2nd)
//   00213228: vstr.32 s15, [r5,#0x4]    ; mat2.m[0][1] = 2.0f       (3rd)
//   0021322c: vldr.32 s14, [r3,#0x10]   ; s14 = fl.datE8
//   00213230: vadd.f32 s15, s14, s15    ; s15 = datE8 + 2.0f
//   00213234: vstr.32 s15, [r6,#0x4]    ; mat1.m[0][1] = datE8+2.0f (4th)
//   00213238: str r2, [r5,#0x8]         ; mat2.m[0][2] = 0.0f       (5th)
//   0021323a: ldr r3, [r3,#0x14]        ; r3 = fl.datEc
//   0021323c: str r3, [r6,#0x8]         ; mat1.m[0][2] = datEc      (6th)
//   0021323e: pop {r4,r5,r6,pc}
//
// Decode notes:
//   * The "valid" pointer test is `lsls rX, rX, #0x1f; bpl` = (ptr &
//     0x40000000) == 0 (bit 30 clear). Null also passes (bit 30 of 0 is
//     clear), so a null slot still runs its chk - the test reproduces this.
//   * The slot chk/reset cascade: each slot, if valid, runs `if (chk(addr)
//     != 0) reset(addr);` (the beq == 0 SKIPS the reset) and then proceeds
//     to the next slot; the prologue and the loop body share this logic
//     (different code, same semantics). The prologue handlers pass
//     `add.w r0, r4, #imm`, the loop handlers pass the literal-pool
//     address - both resolve to the slot's own address (0x6f0390/94/98).
//   * The float constants (the literal pool, verified by hexdump 0x213580):
//       0x213580 s19 = 0x394ccccd = 0.0001953125f  (the axis gain k1)
//       0x213584 s18 = 0x3ccccccd = 0.025f         (the axis offset)
//       0x213588 s21 = 0x3b4ccccd = 0.003125f      (the Z gain k2)
//       0x21358c s20 = 0x3ecccccd = 0.4f           (the Z offset)
//       0x213590 s16 = 0x3ee66666 = 0.45f          (the lerp factor)
//       0x213594     = 0x00000000 = 0.0f           (all the deadzone/roll)
//     The deadzone is 0x31 = 49 (|byte - 0x80| <= 49 -> 0.0f).
//   * vnmls (0x2134ce/ea/46): s = offset - (value * gain) -> dgf::vmlaf(-value, gain, offset). vmla (the lerp):
//     s = dgf::vmlaf(delta, 0.45f, s). Both are CHAINED multiply-accumulates (the product is rounded before the add,
//     src/graphics/vmla.h; the "(FUSED)" annotations of this file's address table are the pre-2026-11-11 reading). The vsub deltas
//     before the vmla are plain subtractions (separate rounding).
//   * denkey[0x2c]: `lsls #0x1d; mi` tests bit 2 (+0.25f), `lsls #0x1c; mi`
//     tests bit 3 (-0.25f). Two separate read-modify-writes of st.plusz.
//   * The camera: RotX(plusz + accDc) into mat2 (from the identity mat1),
//     then RotY(accE0) into mat1 (from mat2), then ApplyMatrix(vec, mat1,
//     st.stateVec). The vec loaded from datE4/E8/Ec at 0x2133a0-a4 is DEAD
//     (fully overwritten by the ApplyMatrix store at 0x2133da). Then the
//     __setbgcamerapos clone overwrites BOTH matrices' row 0, and the lerp
//     uses exactly those overwritten row-0 values.
//   * The ldef slot (0x6f03b0) IS the z-component of the ApplyMatrix source
//     vector (0x6f03a8 + 8): str r3, [r4,#0x28] writes fl.ldef's RAW BITS
//     into stateVec[2] each frame, and ApplyMatrix (0x2133da) then reads it.
//   * HwgpMain (0x6f05a4) is read TWICE in the render tail (0x213446 and
//     0x213472) - reproduced as two separate reads.
//
// UNBOUND in the host: the seams below are nullptr by default. The host
// binds them to the landed native_ports.h / graphics/ targets; the lock
// test binds recorders + fixtures. The sceVu0* math is the landed
// graphics/math.h port (called directly, NOT a seam).

#pragma once
#include "vmla.h"
#include <cstring>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include "math.h"  // gfx::ALVector / ALMatrix / sceVu0* (the landed L0 math)

namespace dgf {

// ── The state block (0x6f0388, r4) ─────────────────────────────────────────
// The 80-byte testNorProcess state, in the ORIGINAL 32-bit layout (every
// field is a 4-byte word; the "pointer" fields hold the original 32-bit
// addresses/values as uint32_t). Offsets are the original's (r4 + imm).
struct TestNorState {
    uint32_t guard;      // +0x00 (0x6f0388) the helper's lazy-chk guard ptr
    uint32_t wgpAddr;    // +0x04 (0x6f038c) the WgpEntry slot (written once)
    uint32_t slotA;      // +0x08 (0x6f0390) lazy chk/reset slot A
    uint32_t slotB;      // +0x0c (0x6f0394) lazy chk/reset slot B
    uint32_t slotC;      // +0x10 (0x6f0398) lazy chk/reset slot C
    float    plusz;      // +0x14 (0x6f039c) the vertical nudge accumulator
    int32_t  trno;       // +0x18 (0x6f03a0) seeded 0, never read here
    uint32_t distPtr;    // +0x1c (0x6f03a4) lazy chk/reset dist ptr
    float    stateVec[3];// +0x20 (0x6f03a8) ApplyMatrix source; [2] is the
                         //   ldef slot (0x6f03b0, shared with the source z)
    float    padB4;      // +0x2c (0x6f03b4) not touched by this function
    float    pos[4];     // +0x30 (0x6f03b8) the eye (x,y,z,w)
    float    lpos[4];    // +0x40 (0x6f03c8) the look-at (x,y,z,w)
};
static_assert(offsetof(TestNorState, slotA) == 0x08, "slotA offset drift");
static_assert(offsetof(TestNorState, plusz) == 0x14, "plusz offset drift");
static_assert(offsetof(TestNorState, distPtr) == 0x1c, "distPtr offset drift");
static_assert(offsetof(TestNorState, stateVec) == 0x20, "stateVec offset drift");
static_assert(offsetof(TestNorState, padB4) == 0x2c, "padB4 offset drift");
static_assert(offsetof(TestNorState, pos) == 0x30, "pos offset drift");
static_assert(offsetof(TestNorState, lpos) == 0x40, "lpos offset drift");
static_assert(sizeof(TestNorState) == 0x50, "TestNorState size drift");

// ── The float block (0x6167d8, r5) ─────────────────────────────────────────
struct TestNorFloats {
    float ldef;   // +0x00 (0x6167d8) seeded 25.0f
    float accDc;  // +0x04 (0x6167dc) seeded -0.5f (the X-axis accumulator)
    float accE0;  // +0x08 (0x6167e0) seeded 0.785f (the Y-axis accumulator)
    float datE4;  // +0x0c (0x6167e4) camera offset (the helper writes mat1[0])
    float datE8;  // +0x10 (0x6167e8) camera offset (the helper writes mat1[1])
    float datEc;  // +0x14 (0x6167ec) camera offset (the helper writes mat1[2])
};
static_assert(offsetof(TestNorFloats, accDc) == 0x04, "accDc offset drift");
static_assert(offsetof(TestNorFloats, accE0) == 0x08, "accE0 offset drift");
static_assert(sizeof(TestNorFloats) == 0x18, "TestNorFloats size drift");

namespace test_nor_process_detail {

// C++17 bit_cast (the project is C++17; std::bit_cast is C++20): the exact
// float constants from the ORIGINAL bit patterns (literal pool 0x213580,
// hexdump-verified) - byte-exact regardless of the compiler's decimal-literal
// rounding.
inline float fbits(uint32_t u) {
    float f;
    std::memcpy(&f, &u, sizeof f);
    return f;
}

inline const float k1    = fbits(0x394ccccdu);  // 0.0001953125f
inline const float c025  = fbits(0x3ccccccdu);  // 0.025f
inline const float k2    = fbits(0x3b4ccccdu);  // 0.003125f
inline const float c40   = fbits(0x3ecccccdu);  // 0.4f
inline const float c45   = fbits(0x3ee66666u);  // 0.45f
inline const float initLdef  = fbits(0x41c80000u); // 25.0f
inline const float initAccDc = fbits(0xbf000000u); // -0.5f
inline const float initAccE0 = fbits(0x3f48f5c3u); // 0.785f

// The "valid" pointer test: `lsls rX, rX, #0x1f; bpl` = (ptr & 0x40000000)
// == 0 (bit 30 clear). Null passes too (bit 30 of 0 is clear).
inline bool ptr30Clear(uint32_t v) { return (v & 0x40000000u) == 0; }

// The inkey absolute-value idiom: `sub #0x80; cmp #0; it lt; rsb.lt` = abs.
inline int32_t inkeyAbs(uint8_t b) {
    int32_t d = static_cast<int32_t>(b) - 0x80;
    return d < 0 ? -d : d;
}

// The null-inkey fallback byte: 0x80 (deadzone center -> 0.0f deltas).
inline constexpr uint8_t deadzoneByte = 0x80;

// -- Sub-call seams (original signatures; the host binds the landed targets,
//    the test binds recorders) ------------------------------------------------
using VoidFn          = void (*)();
using WgpEntryFn      = void* (*)(int index, int kind, int count);  // 0x2244b1
using SlotChkFn       = int (*)(void* slotAddr);                    // 0x17bb65
using SlotResetFn     = void (*)(void* slotAddr);                   // 0x17bda9
using RotateInfFn     = void (*)(float* p);                         // 0x1b1c45
using WgpGetWin0Fn    = void* (*)(void* grp);                       // 0x196e1d
using WinSetViewFn    = void (*)(void* win, float* eye, float* lookAt, float roll);  // 0x196644
using WinAddDbFn      = void (*)(void* win);                        // 0x1962a5
using DelayFn         = void (*)(int n);                            // 0x198e1d

inline VoidFn         s_initMainGame = nullptr;   // 0x1e1901
inline VoidFn         s_bgInitWork   = nullptr;   // 0x1a50a1
inline VoidFn         s_bgReadData   = nullptr;   // 0x1a5221
inline VoidFn         s_cdSyncRead   = nullptr;   // 0x1ad199
inline VoidFn         s_bgSetData    = nullptr;   // 0x1a5201
inline WgpEntryFn     s_wgpEntry     = nullptr;   // 0x2244b1
inline SlotChkFn      s_slotChk      = nullptr;   // 0x17bb65
inline SlotResetFn    s_slotReset    = nullptr;   // 0x17bda9
inline RotateInfFn    s_rotateInfinity = nullptr; // 0x1b1c45
inline WgpGetWin0Fn   s_wgpGetWin0   = nullptr;   // 0x196e1d
inline WinSetViewFn   s_winSetView   = nullptr;   // 0x196644
inline WinAddDbFn     s_winAddDb     = nullptr;   // 0x1962a5
inline VoidFn         s_bgRend       = nullptr;   // 0x1a53b5
inline DelayFn        s_ttDelayTask  = nullptr;   // 0x198e1d

inline void bindInitMainGame(VoidFn f)       { s_initMainGame = f; }
inline void bindBgInitWork(VoidFn f)         { s_bgInitWork   = f; }
inline void bindBgReadData(VoidFn f)         { s_bgReadData   = f; }
inline void bindCdSyncRead(VoidFn f)         { s_cdSyncRead   = f; }
inline void bindBgSetData(VoidFn f)          { s_bgSetData    = f; }
inline void bindWgpEntry(WgpEntryFn f)       { s_wgpEntry     = f; }
inline void bindSlotChk(SlotChkFn f)         { s_slotChk      = f; }
inline void bindSlotReset(SlotResetFn f)     { s_slotReset    = f; }
inline void bindRotateInfinity(RotateInfFn f){ s_rotateInfinity = f; }
inline void bindWgpGetWin0(WgpGetWin0Fn f)   { s_wgpGetWin0   = f; }
inline void bindWinSetView(WinSetViewFn f)   { s_winSetView   = f; }
inline void bindWinAddDb(WinAddDbFn f)       { s_winAddDb     = f; }
inline void bindBgRend(VoidFn f)             { s_bgRend       = f; }
inline void bindTtDelayTask(DelayFn f)       { s_ttDelayTask  = f; }

// -- Global-data seams (pointer-to-slot; the host points these at its real
//    mirrors, the test at fixtures. nullptr = unbound) -----------------------
inline TestNorState*  p_state   = nullptr;  // 0x6f0388 the state block
inline TestNorFloats* p_floats  = nullptr;  // 0x6167d8 the float block
inline void**         p_hwgpMain = nullptr; // 0x6f05a4 the HwgpMain word
inline void**         p_inkeyP  = nullptr;  // 0x6d18c8 the inkeyP word
inline void**         p_denkeyP = nullptr;  // 0x6d1b20 the denkeyP word

// The one slot lazy chk/reset check (the shared handler logic): if the slot
// value is "valid" (bit 30 clear) and chk(slotAddr) != 0, reset(slotAddr).
// The prologue and loop bodies both run A->B->C in that order.
inline void slotChkReset(void* slotAddr, uint32_t slotVal) {
    if (ptr30Clear(slotVal)) {
        int c = s_slotChk ? s_slotChk(slotAddr) : 0;
        if (c != 0 && s_slotReset) s_slotReset(slotAddr);
    }
}
inline void slotCascade(TestNorState& st) {
    slotChkReset(&st.slotA, st.slotA);
    slotChkReset(&st.slotB, st.slotB);
    slotChkReset(&st.slotC, st.slotC);
}

// The __setbgcamerapos clone (0x213200, 30 instr). Overwrites both matrices'
// row 0 from the float block; its lazy guard chk/resets with the STATE BASE
// (0x6f0388) as the argument (not a slot).
inline void setBgCamHelper(TestNorState& st, gfx::ALMatrix& mat2,
                           gfx::ALMatrix& mat1, TestNorFloats& fl) {
    // Guard: if valid(st.guard) { if (chk(0x6f0388) != 0) reset(0x6f0388); }
    if (ptr30Clear(st.guard)) {
        void* base = p_state;  // the 0x6f0388 state base (the chk arg)
        int c = s_slotChk ? s_slotChk(base) : 0;
        if (c != 0 && s_slotReset) s_slotReset(base);
    }
    // 0x21321e..0x21323c: the 6 float stores, pair-interleaved.
    mat2.m[0][0] = 0.0f;                 // 0x21321e str r2, [mat2+0x0]
    mat1.m[0][0] = fl.datE4;             // 0x213226 str r1, [mat1+0x0]
    mat2.m[0][1] = 2.0f;                 // 0x213228 vstr 2.0f, [mat2+0x4]
    mat1.m[0][1] = fl.datE8 + 2.0f;      // 0x213234 vadd; vstr [mat1+0x4]
    mat2.m[0][2] = 0.0f;                 // 0x21338 -> 0x213238 str [mat2+0x8]
    mat1.m[0][2] = fl.datEc;             // 0x21323c str r3, [mat1+0x8]
}

}  // namespace test_nor_process_detail

// The one-time init (0x213266..0x2132fa): WgpEntry + HwgpMain claim, the 5
// bg/game init calls, the A->B->C slot cascade, and the 5 float seeds.
inline void impl_testNorProcessInit() {
    using namespace test_nor_process_detail;
    TestNorState& st = *p_state;
    TestNorFloats& fl = *p_floats;

    // WgpEntry(-1, 0, 6) -> the HwgpMain claim (HwgpMain first, wgpAddr 2nd).
    // Hardening (not in the original, which faults on a null slot): skip the
    // two stores if the slot is null.
    void* slot = s_wgpEntry ? s_wgpEntry(-1, 0, 6) : nullptr;
    if (slot) {
        // 0x21327c: HwgpMain = *slot, the FIRST 32-bit word (zero-extended).
        if (p_hwgpMain) *p_hwgpMain = reinterpret_cast<void*>(
            static_cast<uintptr_t>(*static_cast<uint32_t*>(slot)));
        st.wgpAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(slot)); // 0x21327e
    }
    if (s_initMainGame) s_initMainGame();  // 0x213280
    if (s_bgInitWork) s_bgInitWork();      // 0x213284
    if (s_bgReadData) s_bgReadData();      // 0x213288
    if (s_cdSyncRead) s_cdSyncRead();      // 0x21328c
    if (s_bgSetData) s_bgSetData();        // 0x213290
    slotCascade(st);                       // 0x213294-2a8 (+ handlers)
    // The 5 float seeds, this store order (0x2132ee..0x2132f8):
    fl.accDc = initAccDc;  // 0x2132ee [0x6167dc] = -0.5f
    fl.accE0 = initAccE0;  // 0x2132f2 [0x6167e0] = 0.785f
    fl.ldef  = initLdef;   // 0x2132f4 [0x6167d8] = 25.0f
    st.plusz = 0.0f;       // 0x2132f6 [0x6f039c] = 0
    st.trno  = 0;          // 0x2132f8 [0x6f03a0] = 0
}

// One loop iteration (0x213486..0x213484, falls through back to the head):
// the slot re-checks, the inkey/denkey float deltas, the camera, the lerp,
// and the render tail.
inline void impl_testNorProcessStep() {
    using namespace test_nor_process_detail;
    TestNorState& st = *p_state;
    TestNorFloats& fl = *p_floats;

    // -- slot re-checks (A->B->C cascade) -- 0x213486..0x213496 (+ handlers)
    slotCascade(st);

    // -- input reads (in the original's order) -- 0x213498..0x213314
    void* inkey  = p_inkeyP  ? *p_inkeyP  : nullptr;
    void* denkey = p_denkeyP ? *p_denkeyP : nullptr;
    // Hardening (not in the original, which faults on a null inkeyP/denkeyP):
    // each axis byte falls back to 0x80 (the deadzone center -> 0.0f deltas)
    // and the denkey word to 0 (no plusz nudge).
    uint8_t* ib = reinterpret_cast<uint8_t*>(inkey);
    uint8_t Y = inkey ? ib[0x7f] : deadzoneByte;       // 0x21349e
    int32_t dk = denkey ? *reinterpret_cast<int32_t*>(
                              reinterpret_cast<uint8_t*>(denkey) + 0x2c) : 0;
    uint8_t X = inkey ? ib[0x7e] : deadzoneByte;       // 0x2134be
    // -- s11 = the Y delta -- |Y-128|<=0x31 -> 0.0f, else 0.025f - (float)Y*k1
    float s11 = (inkeyAbs(Y) <= 0x31)
                    ? 0.0f
                    : dgf::vmlaf(-static_cast<float>(Y), k1, c025);
    // -- s10 = the X/C delta -- X out of deadzone ? f(X) : (C out ? f(C) : 0)
    float s10;
    if (inkeyAbs(X) > 0x31)
        s10 = dgf::vmlaf(-static_cast<float>(X), k1, c025);  // 0x2134de-4ea
    else {
        // 0x2132fc: C is read only on the X-deadzone path (as in the original).
        uint8_t C = inkey ? ib[0x7c] : deadzoneByte;   // 0x2132fc
        s10 = (inkeyAbs(C) > 0x31)
                  ? dgf::vmlaf(-static_cast<float>(C), k1, c025)  // 0x21330c->4de
                  : 0.0f;                                       // 0x213310
    }
    // -- the Z block + the two accumulators + the denkey plusz nudge --
    uint8_t Z = inkey ? ib[0x7d] : deadzoneByte;       // 0x213314
    fl.accDc = fl.accDc + s11;                         // 0x213328 vadd; 0x213340 vstr
    float s12 = (inkeyAbs(Z) <= 0x31)
                    ? 0.0f
                    : dgf::vmlaf(-static_cast<float>(Z), k2, c40);  // 0x213330-46
    if ((dk & 0x4) != 0) st.plusz = st.plusz + 0.25f;  // 0x21334a-5a (bit 2)
    if ((dk & 0x8) != 0) st.plusz = st.plusz - 0.25f;  // 0x21335e-74 (bit 3)
    fl.accE0 = fl.accE0 + s10;                         // 0x21337c vadd; 0x213384 vstr
    fl.ldef  = fl.ldef + s12;                          // 0x213380 vadd; 0x213388 vstr
    if (s_rotateInfinity) s_rotateInfinity(&fl.accDc); // 0x21338c
    if (s_rotateInfinity) s_rotateInfinity(&fl.accE0); // 0x213392

    // -- the camera block -- 0x213396..0x2133e2
    uint32_t distPtr = st.distPtr;                         // 0x213396
    gfx::ALVector vec{fl.datE4, fl.datE8, fl.datEc};   // 0x2133a0-a4 (dead)
    float plusz = st.plusz;                            // 0x2133a6
    // distPtr lazy chk/reset (0x2133aa..0x213502), arg = &st.distPtr
    slotChkReset(&st.distPtr, distPtr);
    float ldef = fl.ldef;                              // 0x2133ae
    st.stateVec[2] = ldef;                             // 0x2133b2: the ldef slot
    gfx::ALMatrix mat1{}, mat2{};
    gfx::sceVu0UnitMatrix(mat1);                       // 0x2133b4
    float accDc = fl.accDc;                            // 0x2133b8
    float angX = plusz + accDc;                        // 0x2133c0 (vadd)
    gfx::sceVu0RotMatrixX(angX, mat2, mat1);           // 0x2133c4
    float accE0 = fl.accE0;                            // 0x2133cc
    gfx::sceVu0RotMatrixY(accE0, mat1, mat2);          // 0x2133d0
    gfx::sceVu0ApplyMatrix(vec, mat1,
                           *reinterpret_cast<gfx::ALVector*>(st.stateVec));
                                                       // 0x2133da
    setBgCamHelper(st, mat2, mat1, fl);                // 0x2133e2 (the clone)

    // -- the 0.45 lerp of POS/LPOS toward the (overwritten) row-0 pair --
    // 0x2133e6..0x21345c. vsub (plain) then vmla (FUSED) per component.
    float px0 = st.pos[0], lx0 = st.lpos[0];
    float px1 = st.pos[1], lx1 = st.lpos[1];
    float px2 = st.pos[2], lx2 = st.lpos[2];
    st.pos[0]   = dgf::vmlaf(mat1.m[0][0] - px0, c45, px0);  // 0x213416/42e
    st.lpos[0]  = dgf::vmlaf(mat2.m[0][0] - lx0, c45, lx0);  // 0x21341a/432
    st.pos[1]   = dgf::vmlaf(mat1.m[0][1] - px1, c45, px1);  // 0x21341e/436
    st.lpos[1]  = dgf::vmlaf(mat2.m[0][1] - lx1, c45, lx1);  // 0x213422/43a
    st.pos[2]   = dgf::vmlaf(mat1.m[0][2] - px2, c45, px2);  // 0x213426/43e
    st.lpos[2]  = dgf::vmlaf(mat2.m[0][2] - lx2, c45, lx2);  // 0x21342a/442

    // -- the render tail -- 0x213446..0x213482 (HwgpMain read TWICE)
    void* hwgp = p_hwgpMain ? *p_hwgpMain : nullptr;   // 0x213446
    if (hwgp && s_wgpGetWin0) {
        void* win = s_wgpGetWin0(hwgp);                // 0x213460
        if (s_winSetView)
            s_winSetView(win, st.pos, st.lpos, 0.0f);  // 0x21346e
    }
    hwgp = p_hwgpMain ? *p_hwgpMain : nullptr;         // 0x213472 (AGAIN)
    if (hwgp && s_wgpGetWin0) {
        void* win = s_wgpGetWin0(hwgp);                // 0x213474
        if (s_winAddDb) s_winAddDb(win);               // 0x213478
    }
    if (s_bgRend) s_bgRend();                          // 0x21347c
    if (s_ttDelayTask) s_ttDelayTask(1);               // 0x213480-82
}

// The original as a whole: init, then the infinite frame loop. (The
// production host does NOT call this - it is unbound and non-returning; the
// host drives impl_testNorProcessStep() per frame instead.)
inline void impl_testNorProcess() {
    impl_testNorProcessInit();
    for (;;) impl_testNorProcessStep();
}

}  // namespace dgf
