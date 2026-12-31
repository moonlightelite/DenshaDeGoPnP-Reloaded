// src/graphics/proc_lib_train_model.h — the byte-exact port of
// procLibTrainModel (0x1f77cc, 44 bytes), the library train-model turntable
// frame driver (called per frame by the model menu, proc_model_menu.h:188).
//
// Logic (disassembly-verified 0x1f77cc-0x1f77f6, Thumb):
//   001f77ce: movs r0, #1          r0 = 1
//   001f77d0: bl   0x1b3948        p = getTrainSys(1)  (the trainsys row 1)
//   001f77d4: mov  r5, r0         r5 = p
//   001f77d6: movs r0, #0          r0 = 0
//   001f77d8: bl   0x1f6880        __debugtraindispmove(0, <r1 undefined>)
//   001f77dc: ldr  r3, [r5, #8]    count = p[+0x8]  (the frame count)
//   001f77de: cmp  r3, #0
//   001f77e0: ble  0x1f77f6        if (count <= 0) return
//   001f77e2: movs r4, #0          r4 = 0  (the loop counter)
//   loop:
//   001f77e4: mov  r1, r4          r1 = i  (the car index)
//   001f77e6: movs r2, #1          r2 = 1  (the frame step)
//   001f77e8: ldr  r0, [r5, #0x28] britrain = p[+0x28]  (the britrain block)
//   001f77ea: add  r4, r2          r4++  (i+1)
//   001f77ec: bl   0x1b207c        changeBriTrain1Frm(britrain, i, 1)
//   001f77f0: ldr  r3, [r5, #8]    count = p[+0x8]  (re-read)
//   001f77f2: cmp  r3, r4
//   001f77f4: bgt  loop            if (count > i+1) loop
//   001f77f6: pop  {r3, r4, r5, pc}
//
// The loop runs exactly `count` times (i = 0 .. count-1): the counter is
// incremented BEFORE the bl, and the bgt compares count > (i+1), so the last
// iteration is i = count-1 (when count > count is false).
//
// The three callees are bindable seams: the test binds recorders; production
// binds the native_ports.h implementations (getTrainSys at native_ports.h:874,
// __debugtraindispmove at :11653, changeBriTrain1Frm at :4785). The
// native_ports.h:2924 forwarder calls impl_procLibTrainModel at integration.
#pragma once

#include <cstdint>

namespace dgf {
namespace plm {

// ── Callee seams ──────────────────────────────────────────────────────────
// getTrainSys(int) @ 0x1b3948 — the trainsys row (0x2ac-stride). Returns a
// host pointer to the 0x2ac-byte trainsys block (or nullptr).
using GetTrainSysFn = void* (*)(int index);
inline GetTrainSysFn s_getTrainSys = nullptr;
inline void bindGetTrainSys(GetTrainSysFn f) { s_getTrainSys = f; }

// __debugtraindispmove(int, int) @ 0x1f6880 — a debug train-move function.
// The original calls it with r0=0 and r1 undefined; the port passes (0, 0).
using DebugTrainDispMoveFn = void (*)(int a, int b);
inline DebugTrainDispMoveFn s_debugTrainDispMove = nullptr;
inline void bindDebugTrainDispMove(DebugTrainDispMoveFn f) { s_debugTrainDispMove = f; }

// changeBriTrain1Frm(_britrain*, int, int) @ 0x1b207c — the brightness-train
// frame advance. Args: the britrain block, the car index, the frame step.
using ChangeBriTrain1FrmFn = void (*)(void* britrain, int carIdx, int step);
inline ChangeBriTrain1FrmFn s_changeBriTrain1Frm = nullptr;
inline void bindChangeBriTrain1Frm(ChangeBriTrain1FrmFn f) { s_changeBriTrain1Frm = f; }

// ── procLibTrainModel (0x1f77cc) — the byte-exact port ────────────────────
// No parameters (the original reads only the getTrainSys(1) global). The
// trainsys row 1 is a host-width mirror: the original's +0x8 (count) and
// +0x28 (britrain) words are read by the same offsets.
inline void impl_procLibTrainModel() {
    if (!s_getTrainSys) return;  // hardening (the original would fault)
    auto* p = s_getTrainSys(1);
    if (!p) return;  // hardening (the original would fault)
    if (s_debugTrainDispMove) s_debugTrainDispMove(0, 0);  // 0x1f77d8
    auto* words = static_cast<uint32_t*>(p);
    const int count = static_cast<int>(words[0x8 / 4]);  // 0x1f77dc: p[+0x8]
    if (count <= 0) return;  // 0x1f77e0: ble
    for (int i = 0; i < count; ++i) {  // 0x1f77e2-e4: the frame loop
        void* britrain = reinterpret_cast<void*>(words[0x28 / 4]);  // 0x1f77e8: p[+0x28]
        if (s_changeBriTrain1Frm) s_changeBriTrain1Frm(britrain, i, 1);  // 0x1f77ec
    }
}

}  // namespace plm
}  // namespace dgf
