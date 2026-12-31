// tests/view_chain_data.h - recorded frame of the original's EXTERIOR view for tests/view_chain_test.cpp (same struct as tools/lane/mk_view_chain_data.py writes).
// Frame: orig_wheel0 (Yamanote diagram 01 at Osaki, exterior view by KEY_S, macro 0 of vmac_a_a_0.vma: _CameraScale 1.2, roll 0), GL frame 4860 of the original's per-draw recorder
// (RPi5, ~/impl_lane/ext/out/orig_wheel0): the uMVPMatrix of its first baked world draw (unit w row), GL upload order, binary32 bit patterns.
// The registers of that frame were not recorded (the capture predates the frame gate's view words, tools/lane/view_words.h): bv / cv0 / cv1 are the port's BaseVector (A) and CameraVec0 / CameraVec1 of the
// same state (twoPointCameraVecs from the route sample at macro 0, DGF_VIEW_CHAIN_DBG on the Windows lane, 2026-11-11); they reproduce all 16 recorded entries bit for bit, which pins the chain from the
// camera vectors to the matrix (WinSetView basis, SetAfterUpdateFunc / ALCameraImpGLES::Use, near 0.9, Mul44_34 with [I | -BaseVector]) against the original. mk_view_chain_data.py replaces this file with
// frames carrying the original's own registers once orig_view_sync.sh has run.
#pragma once
#include <cstdint>

struct ViewChainFrame {
    int swap, vt;
    bool xyz;
    uint32_t rx, ry, roll;
    uint32_t cv0[3], cv1[3], bv[3];
    uint32_t mvp[16];
};

static const ViewChainFrame kViewChainFrames[] = {
    // orig_wheel0 frame 4860
    {4860, 3, false, 0x00000000u, 0x00000000u, 0x00000000u,
     {0xc07c1f9cu, 0x40a5df80u, 0xc07fa2d9u}, {0xc0dccf00u, 0x3f67122cu, 0xc1945c00u}, {0xc4f8cadbu, 0xc0400000u, 0x45d684f4u},
     {0x3fc1d6e5u, 0xbe1b665fu, 0xbe447d16u, 0xbe4431a2u, 0x33ad15d8u, 0x4028f396u, 0xbe8e0bcdu, 0xbe8dd541u, 0xbe9dc624u, 0xbf3eec25u, 0xbf716761u, 0xbf710aaeu, 0x45a0718eu, 0x45964170u, 0x45be33f1u, 0x45bdf21bu}},
    // vwext1 freeze fz0: the frame-gated original (orig_view_sync.sh, Yamanote 01, exterior key, rule GEF rundist 20 m, ~19 km/h, ViewType 3), GL frame 2706 / swap 2707 of the ring; the registers (CameraVec0 / CameraVec1 / BaseVector)
    // are the gate snapshot's of the presented frame (stop.cur)
    {2707, 3, false, 0x00000000u, 0x00000000u, 0x00000000u,
     {0xc0800bacu, 0x40a5df80u, 0xc07d72c6u}, {0xc0dccf00u, 0x3f67122cu, 0xc1945c00u}, {0xc4f8cadbu, 0xc0400000u, 0x45d684f4u},
     {0x3fc20441u, 0xbe17ba34u, 0xbe401ec6u, 0xbe3fd500u, 0x3345cfd0u, 0x4028f854u, 0xbe8ddbb9u, 0xbe8da540u, 0xbe9a3fd4u, 0xbf3ed827u, 0xbf71a6acu, 0xbf7149e0u, 0x459f0ea4u, 0x45966a09u, 0x45bead2bu, 0x45be6b25u}},
};
static const int kViewChainFrameCount = 2;
