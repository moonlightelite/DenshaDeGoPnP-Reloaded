// src/graphics/vmla.h - the multiply-accumulate of the original's ARM VFP / NEON units.
//
// `vmla.f32`, `vmls.f32`, `vnmla.f32` and `vnmls.f32` (VFP scalar and NEON vector forms alike) are CHAINED multiply-accumulates: the product is rounded
// to binary32, then the sum is rounded again (ARM ARM, VMLA (floating-point): FPAdd(FPMul(..)), two roundings). The fused single-rounding forms are the
// separate `vfma.f32` / `vfms.f32` / `vfnma.f32` / `vfnms.f32` mnemonics of VFPv4, and the disassembly of the camera / matrix / route code
// (WinSetViewXYZ, ALMatrixImp::LookAt, ALMatrix44Imp::Mul44_34, ALCameraImpGLES::Use, trRilPosToVector2, ...) shows only the chained ones.
//
// Evidence (2026-11-11, local/research/vertex_precision_2026-11-11.md): the camera chain GameViewProc -> WinSetViewXYZ -> SetAfterUpdateFunc (ZVectorToMatrix3,
// ALQuatImp::Assign, ALMatrixImp::AssignQuat, ALVectorImp::Rot2) -> ALCameraImpGLES::Use (ALMatrixImp::LookAt) -> ALMatrix44Imp::Mul44_34 reproduces the rotation
// block (12 of 16 entries) of the original's recorded uMVPMatrix bit for bit in 480 of 480 entries (40 frame-synchronous ring frames of Tokaido 44 / Chuo 13 /
// Yamanote 01) with chained multiply-adds, and in 330 of 480 with the single-rounding `fmaf` the L0 layer used before (tools/lane/ in lab_cam.cpp; the lab prints
// both). The port's own cant EMA `comp += (val - comp) * 0.2` (native_ports.h addViewCantStep, plain mul + add) has matched the original bit for bit in 934 of 934
// frames since 2026-11-10 (tests/cam_timeline_replay_test.cpp): the same semantics.
//
// vmlaf(a, b, c) = round(round(a * b) + c). DGF_VMLA_FUSED=1 (default off) restores the single-rounding fmaf the port used before, for A/B runs.
#pragma once
#include <cmath>
#include <cstdlib>

namespace dgf {

inline bool vmlaFusedLegacy() {
    static const bool on = [] {
        const char* e = std::getenv("DGF_VMLA_FUSED");
        return e != nullptr && e[0] == '1';
    }();
    return on;
}

// a * b + c with the ARM chained multiply-accumulate semantics (the product is rounded to binary32 before the add; the build is -ffp-contract=off, the volatile
// keeps a host compiler that ignores the flag from fusing it).
inline float vmlaf(float a, float b, float c) {
    if (vmlaFusedLegacy()) return std::fmaf(a, b, c);
    volatile float p = a * b;
    return p + c;
}

}  // namespace dgf
