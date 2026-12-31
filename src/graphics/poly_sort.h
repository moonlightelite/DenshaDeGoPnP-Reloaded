// src/graphics/poly_sort.h
//
// Byte-exact port of the _sortPoly* family + the SetPOLY_* emitters from the
// original ARM game (Ghidra program `dgf`, ARM/little/32/v8, image base 0x8000).
//
// The SetPOLY_* emitters are all single-instruction `bx lr` stubs in this ARM
// port (they do nothing and return immediately; the packet initialization they
// are supposed to perform is a no-op here). The _sortPoly* functions are the
// per-type record emitters: they compute the poly record fields (the LIVE part),
// call WinGetCommonPacket (which always returns 0 in this ARM port -- its body
// is `movs r0, #0; str r0, [r4]; bx lr` -- so the packet-emission part is DEAD),
// and return 0.
//
// Conventions match src/graphics/sort_poly.h (the 0x7c-byte poly record layout,
// the bindable seams, the dgf::gfx namespace).
//
// Ground truth = the disassembly, instruction-by-instruction.

#pragma once

#include <cmath>
#include <cstdint>

namespace dgf {
namespace gfx {

namespace polysort_detail {

// -- Bindable seams ----------------------------------------------------------
// WinGetCommonPacket @ 0x195c94 -- allocates a common packet (returns a
// pointer, or 0). In this ARM port the body is a stub that always returns 0,
// so the packet-emission part of the _sortPoly* functions is DEAD.
using WinGetCommonPacketFn = uint32_t (*)(uint32_t count);
// WinAddCommonPacketDirect @ 0x195cac -- appends the common packet to the
// window. In this ARM port the body is a no-op stub.
using WinAddCommonPacketDirectFn = void (*)(void* win, uint32_t count, uint32_t a3);
// The SetPOLY_* emitters (all `bx lr` stubs in this ARM port).
using SetPolyEmitterFn = void (*)(uint32_t pkt);

inline WinGetCommonPacketFn s_winGetCommonPacket = nullptr;
inline WinAddCommonPacketDirectFn s_winAddCommonPacketDirect = nullptr;
inline SetPolyEmitterFn s_setPOLY_F3 = nullptr;
inline SetPolyEmitterFn s_setPOLY_F4 = nullptr;
inline SetPolyEmitterFn s_setPOLY_FT3 = nullptr;
inline SetPolyEmitterFn s_setPOLY_G2 = nullptr;
inline SetPolyEmitterFn s_setPOLY_G3 = nullptr;
inline SetPolyEmitterFn s_setPOLY_G4 = nullptr;
inline SetPolyEmitterFn s_setPOLY_GT3 = nullptr;
inline SetPolyEmitterFn s_setPOLY_GT4 = nullptr;
inline SetPolyEmitterFn s_setDB_POLY_FT3 = nullptr;

// SCREEN_WIDTH (0x6c7c78) / SCREEN_HEIGHT (0x6c7c74) -- the display dimensions
// used by the FastF4 / FastG4 XOFF / Ybase_screen computations.
inline int* s_screenWidth = nullptr;
inline int* s_screenHeight = nullptr;

// -- Bind helpers ------------------------------------------------------------
inline void bindWinGetCommonPacket(WinGetCommonPacketFn f) { s_winGetCommonPacket = f; }
inline void bindWinAddCommonPacketDirect(WinAddCommonPacketDirectFn f) { s_winAddCommonPacketDirect = f; }
inline void bindSetPOLY_F3(SetPolyEmitterFn f) { s_setPOLY_F3 = f; }
inline void bindSetPOLY_F4(SetPolyEmitterFn f) { s_setPOLY_F4 = f; }
inline void bindSetPOLY_FT3(SetPolyEmitterFn f) { s_setPOLY_FT3 = f; }
inline void bindSetPOLY_G2(SetPolyEmitterFn f) { s_setPOLY_G2 = f; }
inline void bindSetPOLY_G3(SetPolyEmitterFn f) { s_setPOLY_G3 = f; }
inline void bindSetPOLY_G4(SetPolyEmitterFn f) { s_setPOLY_G4 = f; }
inline void bindSetPOLY_GT3(SetPolyEmitterFn f) { s_setPOLY_GT3 = f; }
inline void bindSetPOLY_GT4(SetPolyEmitterFn f) { s_setPOLY_GT4 = f; }
inline void bindSetDB_POLY_FT3(SetPolyEmitterFn f) { s_setDB_POLY_FT3 = f; }
inline void bindScreenWidth(int* p) { s_screenWidth = p; }
inline void bindScreenHeight(int* p) { s_screenHeight = p; }

// -- one2pi: 12-bit angle to radians (0x1b1ba4) -------------------------------
// Normalizes the angle to [0, 4096) (if r >= 0x1000: r &= 0xfff; if r < 0:
// r += 0x1000), multiplies by 2*pi/4096, and wraps (if result >= pi: subtract
// 2*pi). Byte-exact constants: 2*pi/4096 = 0x3B17F7D3, pi = 0x40490FDB,
// 2*pi = 0x40C90FDB.
inline float one2pi(int a) {
    int r = a;
    if (r >= 0x1000) r &= 0xfff;
    else if (r < 0) r += 0x1000;
    float f = (float)r * 0.0015339808305725455f;  // 2*pi/4096
    if (f >= 3.1415927410125732f) f -= 6.2831854820251465f;  // wrap if >= pi
    return f;
}

// -- round-half-away-from-zero (the F4 rounding) ------------------------------
// The F4 rounding of the rotated vertex components: round(f) = (int)(f + 0.5)
// for f >= 0, (int)(f - 0.5) for f < 0.
inline int roundHalfAway(float f) {
    return (f >= 0.0f) ? (int)(f + 0.5f) : (int)(f - 0.5f);
}

}  // namespace polysort_detail

// -- The SetPOLY emitters (all `bx lr` stubs in this ARM port) ----------------
// Each is a single `bx lr` instruction (4 bytes): they do nothing and return
// immediately. The packet initialization they are supposed to perform is a
// no-op in this port; the _sortPoly* functions write the record fields directly.
inline void SetPOLY_F3(uint32_t pkt) { (void)pkt; }
inline void SetPOLY_F4(uint32_t pkt) { (void)pkt; }
inline void SetPOLY_FT3(uint32_t pkt) { (void)pkt; }
inline void SetPOLY_G2(uint32_t pkt) { (void)pkt; }
inline void SetPOLY_G3(uint32_t pkt) { (void)pkt; }
inline void SetPOLY_G4(uint32_t pkt) { (void)pkt; }
inline void SetPOLY_GT3(uint32_t pkt) { (void)pkt; }
inline void SetPOLY_GT4(uint32_t pkt) { (void)pkt; }
inline void SetDB_POLY_FT3(uint32_t pkt) { (void)pkt; }

// -- The sort family -----------------------------------------------------------

// _sortPolyF3 @ 0x1b0708 (80 bytes)
// LIVE: count = 1; WinGetCommonPacket(1); return 0.
// DEAD (gated on WinGetCommonPacket != 0, never in this port):
//   W1 = a6 | (a7 << 16); W2 = a2 | (a3 << 16); W3 = a4 | (a5 << 16)
//   SetPOLY_F3(pkt)
//   pkt[+8] = W2; pkt[+4] = a8; pkt[+0xc] = W3; pkt[+0x10] = W1
//   WinAddCommonPacketDirect(win, 1, a8)
inline int _sortPolyF3(void* win, int a2, int a3, int a4, int a5, int a6,
                       int a7, int a8, uint64_t a10) {
    using namespace polysort_detail;
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7; (void)a10;
    uint32_t pkt = s_winGetCommonPacket ? s_winGetCommonPacket(1) : 0;
    if (pkt) {
        uint32_t W1 = (uint32_t)(uint32_t)a6 | ((uint32_t)(uint32_t)a7 << 16);
        uint32_t W2 = (uint32_t)(uint32_t)a2 | ((uint32_t)(uint32_t)a3 << 16);
        uint32_t W3 = (uint32_t)(uint32_t)a4 | ((uint32_t)(uint32_t)a5 << 16);
        if (s_setPOLY_F3) s_setPOLY_F3(pkt);
        uint32_t* p = (uint32_t*)(uintptr_t)pkt;
        p[2] = W2;   // pkt[+8]
        p[1] = (uint32_t)(uint32_t)a8;  // pkt[+4]
        p[3] = W3;   // pkt[+0xc]
        p[4] = W1;   // pkt[+0x10]
        if (s_winAddCommonPacketDirect)
            s_winAddCommonPacketDirect(win, 1, (uint32_t)(uint32_t)a8);
    }
    return 0;
}

// _sortFastPolyF4 @ 0x1b0758 (154 bytes)
// FAST F4: no rotation, no scaling -- just the raw vertex offsets + the screen
// offset. LIVE: count = 1; XOFF = 0x800 - SW/2; YOFF = 2*(0x800 - SH/2);
// for each of the 4 vertices: x_out = (x + XOFF) << 4, y_out = y + YOFF;
// WinGetCommonPacket(1); return 0.
// DEAD (gated on WinGetCommonPacket != 0, never in this port):
//   word_i = x_out_i | (y_out_i << 19)
//   SetPOLY_F4(pkt)
//   pkt[+4] = a10.low; pkt[+8] = word0; pkt[+0xc] = word1;
//   pkt[+0x10] = word2; pkt[+0x14] = word3
//   WinAddCommonPacketDirect(win, 1, a10.low)
// Vertices (from the disasm): V1 = (a2, a3), V2 = (a4, a5),
// V3 = (a6, a7), V4 = (a8, a9).
inline int _sortFastPolyF4(void* win, int a2, int a3, int a4, int a5,
                           int a6, int a7, int a8, int a9, uint64_t a10,
                           int a11, int a12, int a13, int a14, int a15,
                           int a16) {
    using namespace polysort_detail;
    (void)a11; (void)a12; (void)a13; (void)a14; (void)a15; (void)a16;
    int a10_lo = (int)(a10 & 0xffffffffu);
    int SW = s_screenWidth ? *s_screenWidth : 512;
    int SH = s_screenHeight ? *s_screenHeight : 240;
    int XOFF = 0x800 - SW / 2;  // C++ int division = trunc-toward-zero
    int YOFF = 2 * (0x800 - SH / 2);

    // The 4 vertices (raw coords, no rotation/scaling):
    int Vx[4] = {a2, a4, a6, a8};
    int Vy[4] = {a3, a5, a7, a9};
    int x_out[4], y_out[4];
    for (int i = 0; i < 4; i++) {
        x_out[i] = (Vx[i] + XOFF) << 4;
        y_out[i] = Vy[i] + YOFF;
    }

    uint32_t pkt = s_winGetCommonPacket ? s_winGetCommonPacket(1) : 0;
    if (pkt) {
        // DEAD (never in this port):
        uint32_t word[4];
        for (int i = 0; i < 4; i++) {
            word[i] = (uint32_t)(uint32_t)x_out[i] |
                      ((uint32_t)(uint32_t)y_out[i] << 19);
        }
        if (s_setPOLY_F4) s_setPOLY_F4(pkt);
        uint32_t* p = (uint32_t*)(uintptr_t)pkt;
        p[1] = (uint32_t)(uint32_t)a10_lo;  // pkt[+4]
        p[2] = word[0];   // pkt[+8]
        p[3] = word[1];   // pkt[+0xc]
        p[4] = word[2];   // pkt[+0x10]
        p[5] = word[3];   // pkt[+0x14]
        if (s_winAddCommonPacketDirect)
            s_winAddCommonPacketDirect(win, 1, (uint32_t)(uint32_t)a10_lo);
    }
    return 0;
}

// _sortPolyF4 @ 0x1b0808 (1358 bytes)
// FULL F4: 2D rotation (RotZ(angle)) of the 4 vertices, then scaling.
// LIVE: scaleX = a12/4096; scaleY = a13/4096; angle = one2pi(a14);
// M2 = RotZ(angle); Xbase = a2 + a10.high; Ybase = a3;
// for each of the 4 vertices: d = M2 * V; (rx, ry) = roundHalfAway(d);
// X = (int)(Xbase + rx * scaleX); Y = (int)(Ybase + ry * scaleY);
// x_out = (X + XOFF) << 4; y_out = Y + YOFF;
// WinGetCommonPacket(1); return 0.
// DEAD (gated on WinGetCommonPacket != 0, never in this port):
//   word_i = x_out_i | (y_out_i << 19)
//   SetPOLY_F4(pkt)
//   pkt[+4] = a10.low; pkt[+8] = word0; pkt[+0xc] = word1;
//   pkt[+0x10] = word2; pkt[+0x14] = word3
//   WinAddCommonPacketDirect(win, 1, a10.low)
// Vertices: V1 = (-a10.high, -a11), V2 = (Xbase - a4, a5 - a11 - a3),
// V3 = (Xbase - a9, a7 - a11 - a3), V4 = (Xbase - a8, a9 - a11 - a3).
inline int _sortPolyF4(void* win, int a2, int a3, int a4, int a5, int a6,
                       int a7, int a8, int a9, uint64_t a10, int a11,
                       int a12, int a13, int a14, int a15, int a16) {
    using namespace polysort_detail;
    (void)a6; (void)a15; (void)a16;
    int a10_lo = (int)(a10 & 0xffffffffu);
    int a10_hi = (int)(a10 >> 32);

    // LIVE computation (the result is discarded because WinGetCommonPacket
    // returns 0 in this ARM port):
    float scaleX = (float)a12 * (1.0f / 4096.0f);
    float scaleY = (float)a13 * (1.0f / 4096.0f);
    float angle = one2pi(a14);
    float cos_a = cosf(angle);
    float sin_a = sinf(angle);

    int Xbase = a2 + a10_hi;
    int Ybase = a3;

    int SW = s_screenWidth ? *s_screenWidth : 512;
    int SH = s_screenHeight ? *s_screenHeight : 240;
    int XOFF = 0x800 - SW / 2;
    int YOFF = 2 * (0x800 - SH / 2);

    // The 4 vertices (2D, z = 0):
    int Vx[4] = {-a10_hi, Xbase - a4, Xbase - a9, Xbase - a8};
    int Vy[4] = {-a11, a5 - a11 - a3, a7 - a11 - a3, a9 - a11 - a3};

    int x_out[4], y_out[4];
    for (int i = 0; i < 4; i++) {
        // M2 = RotZ(angle): d.x = cos*Vx - sin*Vy, d.y = sin*Vx + cos*Vy
        float dx = cos_a * (float)Vx[i] - sin_a * (float)Vy[i];
        float dy = sin_a * (float)Vx[i] + cos_a * (float)Vy[i];
        int rx = roundHalfAway(dx);
        int ry = roundHalfAway(dy);
        int X = (int)(Xbase + rx * scaleX);
        int Y = (int)(Ybase + ry * scaleY);
        x_out[i] = (X + XOFF) << 4;
        y_out[i] = Y + YOFF;
    }

    uint32_t pkt = s_winGetCommonPacket ? s_winGetCommonPacket(1) : 0;
    if (pkt) {
        // DEAD (never in this port):
        uint32_t word[4];
        for (int i = 0; i < 4; i++) {
            word[i] = (uint32_t)(uint32_t)x_out[i] |
                      ((uint32_t)(uint32_t)y_out[i] << 19);
        }
        if (s_setPOLY_F4) s_setPOLY_F4(pkt);
        uint32_t* p = (uint32_t*)(uintptr_t)pkt;
        p[1] = (uint32_t)(uint32_t)a10_lo;  // pkt[+4]
        p[2] = word[0];   // pkt[+8]
        p[3] = word[1];   // pkt[+0xc]
        p[4] = word[2];   // pkt[+0x10]
        p[5] = word[3];   // pkt[+0x14]
        if (s_winAddCommonPacketDirect)
            s_winAddCommonPacketDirect(win, 1, (uint32_t)(uint32_t)a10_lo);
    }
    return 0;
}

// _sortPolyG3 @ 0x1b0cd8 (188 bytes)
// G3 (a general triangle/quad, count = 2): no computation -- just the raw
// word packing. LIVE: count = 2; WinGetCommonPacket(2); return 0.
// DEAD (gated on WinGetCommonPacket != 0, never in this port):
//   W1 = a6 | (a7 << 16); W2 = a4 | (a5 << 16); W3 = a2 | (a3 << 16)
//   SetPOLY_G3(pkt)
//   pkt[+0x10] = W2; pkt[+8] = W3; pkt[+4] = a4; pkt[+0xc] = a5;
//   pkt[+0x18] = W1; pkt[+0x14] = a7
//   WinAddCommonPacketDirect(win, 2, a7)
inline int _sortPolyG3(void* win, int a2, int a3, int a4, int a5, int a6,
                       int a7, int a8, int a9, uint64_t a10) {
    using namespace polysort_detail;
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a8; (void)a9;
    (void)a10;
    uint32_t pkt = s_winGetCommonPacket ? s_winGetCommonPacket(2) : 0;
    if (pkt) {
        uint32_t W1 = (uint32_t)(uint32_t)a6 | ((uint32_t)(uint32_t)a7 << 16);
        uint32_t W2 = (uint32_t)(uint32_t)a4 | ((uint32_t)(uint32_t)a5 << 16);
        uint32_t W3 = (uint32_t)(uint32_t)a2 | ((uint32_t)(uint32_t)a3 << 16);
        if (s_setPOLY_G3) s_setPOLY_G3(pkt);
        uint32_t* p = (uint32_t*)(uintptr_t)pkt;
        p[4] = W2;   // pkt[+0x10]
        p[2] = W3;   // pkt[+8]
        p[1] = (uint32_t)(uint32_t)a4;  // pkt[+4]
        p[3] = (uint32_t)(uint32_t)a5;  // pkt[+0xc]
        p[6] = W1;   // pkt[+0x18]
        p[5] = (uint32_t)(uint32_t)a7;  // pkt[+0x14]
        if (s_winAddCommonPacketDirect)
            s_winAddCommonPacketDirect(win, 2, (uint32_t)(uint32_t)a7);
    }
    return 0;
}

// _sortFastPolyG4 @ 0x1b0d3c (216 bytes)
// FAST G4: no rotation, no scaling -- just the raw vertex offsets + the screen
// offset. Note: G4 swaps X and Y relative to F4 (the X_i use Xbase = a3 and
// scaleX; the Y_i use Ybase = a2 and scaleY; the final word packing uses
// low = (Y_i + XOFF) << 4, high = Ybase_screen + X_i/2, << 20).
// LIVE: count = 2; XOFF = 0x800 - SW/2; Ybase_screen = 0x800 - SH/2;
// for each of the 4 vertices: x_out = (x + XOFF) << 4, y_out = y + Ybase_screen;
// WinGetCommonPacket(2); return 0.
// DEAD (gated on WinGetCommonPacket != 0, never in this port):
//   word_i = x_out_i | (y_out_i << 20)
//   SetPOLY_G4(pkt)
//   pkt[+8] = word4; pkt[+0x20] = word1; pkt[+0x18] = word2;
//   pkt[+0xc] = a6; pkt[+4] = a4.low; pkt[+0x1c] = a10.high;
//   pkt[+0x14] = a8; pkt[+0x10] = word3
//   WinAddCommonPacketDirect(win, 2, a8)
// Vertices: V1 = (-a11, -a12), V2 = (a4 - a2, a5 - a3.low),
// V3 = (a6.low - a2, a7 - a3.low), V4 = (a9 - a2, a10.low - a3.low).
inline int _sortFastPolyG4(void* win, int a2, uint64_t a3, int a4, int a5,
                           uint64_t a6, int a7, int a8, int a9,
                           uint64_t a10, int a11, int a12, int a13,
                           int a14, int a15, int a16) {
    using namespace polysort_detail;
    (void)a13; (void)a14; (void)a15; (void)a16;
    int a3_lo = (int)(a3 & 0xffffffffu);
    int a6_lo = (int)(a6 & 0xffffffffu);
    int a10_lo = (int)(a10 & 0xffffffffu);
    int a10_hi = (int)(a10 >> 32);

    int SW = s_screenWidth ? *s_screenWidth : 512;
    int SH = s_screenHeight ? *s_screenHeight : 240;
    int XOFF = 0x800 - SW / 2;
    int Ybase_screen = 0x800 - SH / 2;

    // The 4 vertices (raw offsets, no rotation/scaling). Note: G4 swaps X/Y
    // relative to F4 -- the X component uses a3 (Xbase) and the Y component
    // uses a2 (Ybase).
    int Vx[4] = {-a11, a4 - a2, a6_lo - a2, a9 - a2};
    int Vy[4] = {-a12, a5 - a3_lo, a7 - a3_lo, a10_lo - a3_lo};
    int x_out[4], y_out[4];
    for (int i = 0; i < 4; i++) {
        // G4: low = (Y_i + XOFF) << 4, high = Ybase_screen + X_i/2
        x_out[i] = (Vy[i] + XOFF) << 4;
        y_out[i] = Ybase_screen + Vx[i] / 2;  // C++ int division = trunc-toward-zero
    }

    uint32_t pkt = s_winGetCommonPacket ? s_winGetCommonPacket(2) : 0;
    if (pkt) {
        // DEAD (never in this port):
        uint32_t word[4];
        for (int i = 0; i < 4; i++) {
            word[i] = (uint32_t)(uint32_t)x_out[i] |
                      ((uint32_t)(uint32_t)y_out[i] << 20);
        }
        if (s_setPOLY_G4) s_setPOLY_G4(pkt);
        uint32_t* p = (uint32_t*)(uintptr_t)pkt;
        p[2] = word[3];   // pkt[+8] = word4
        p[8] = word[0];   // pkt[+0x20] = word1
        p[6] = word[1];   // pkt[+0x18] = word2
        p[3] = (uint32_t)(uint32_t)a6_lo;  // pkt[+0xc] = a6
        p[1] = (uint32_t)(uint32_t)a4;     // pkt[+4] = a4.low
        p[7] = (uint32_t)(uint32_t)a10_hi;  // pkt[+0x1c] = a10.high
        p[5] = (uint32_t)(uint32_t)a8;      // pkt[+0x14] = a8
        p[4] = word[2];   // pkt[+0x10] = word3
        if (s_winAddCommonPacketDirect)
            s_winAddCommonPacketDirect(win, 2, (uint32_t)(uint32_t)a8);
    }
    return 0;
}

// _sortPolyG4 @ 0x1b0e14 (1266 bytes)
// DEAD (gated on WinGetCommonPacket != 0, never in this port): the SetPOLY_G4 +
// the packet field writes + the WinAddCommonPacketDirect(win, 2, p13).
// The G4 general-quad poly (19 params, returns void): 4 vertices rotated by
// one2pi(p18), scaled by p16/4096 (X) + p17/4096 (Y), offset by (p2, p3),
// packed as word_i = low_i | (high_i << 20) with low_i =
// ((int)((float)p2 + x_rot_i * scaleX) + XOFF) << 4 and high_i = YOFF +
// ((int)((float)p3 + y_rot_i * scaleY) / 2). RESOLVED 2026-09-04 from the Ghidra
// decompiler + disassembly: scaleX = param_16/4096 (s19, [sp+0x11c]),
// scaleY = param_17/4096 (s20, [sp+0x120]), angle = one2pi(param_18); the
// earlier best guess (scaleX=a13/scaleY=a12/angle=a14) was wrong.
inline void _sortPolyG4(void* win, int p2, int p3, uint32_t p4, int p5, int p6,
                        uint32_t p7, int p8, int p9, uint32_t p10, int p11,
                        int p12, uint32_t p13, int p14, int p15, int p16,
                        int p17, int p18, int p19) {
    using namespace polysort_detail;
    (void)p4; (void)p7; (void)p10; (void)p13; (void)p19;
    // LIVE computation (the result is discarded because WinGetCommonPacket
    // returns 0 in this ARM port):
    float scaleX = (float)p16 * (1.0f / 4096.0f);  // param_16 / 4096
    float scaleY = (float)p17 * (1.0f / 4096.0f);  // param_17 / 4096
    float angle = one2pi(p18);                     // one2pi(param_18)
    float cos_a = cosf(angle);
    float sin_a = sinf(angle);
    int Xbase = p14 + p2;  // iVar4 = param_14 + param_2
    int Ybase = p15 + p3;  // iVar5 = param_15 + param_3
    int SW = s_screenWidth ? *s_screenWidth : 512;
    int SH = s_screenHeight ? *s_screenHeight : 240;
    int XOFF = 0x800 - SW / 2;
    int YOFF = 0x800 - SH / 2;
    // The 4 vertices (2D, z = 0):
    int Vx[4] = {-p14, p5 - Xbase, p8 - Xbase, p11 - Xbase};
    int Vy[4] = {-p15, p6 - Ybase, p9 - Ybase, p12 - Ybase};
    uint32_t low[4], high[4];
    for (int i = 0; i < 4; i++) {
        // M2 = RotZ(angle): d.x = cos*Vx - sin*Vy, d.y = sin*Vx + cos*Vy
        float dx = cos_a * (float)Vx[i] - sin_a * (float)Vy[i];
        float dy = sin_a * (float)Vx[i] + cos_a * (float)Vy[i];
        int rx = roundHalfAway(dx);
        int ry = roundHalfAway(dy);
        low[i] = (uint32_t)(((int)((float)p2 + (float)rx * scaleX) + XOFF) << 4);
        high[i] = (uint32_t)(YOFF + ((int)((float)p3 + (float)ry * scaleY) / 2));
    }
    uint32_t pkt = s_winGetCommonPacket ? s_winGetCommonPacket(2) : 0;
    if (pkt) {
        // DEAD (never in this port):
        uint32_t word[4];
        for (int i = 0; i < 4; i++) {
            word[i] = low[i] | (high[i] << 20);
        }
        if (s_setPOLY_G4) s_setPOLY_G4(pkt);
        uint32_t* p = (uint32_t*)(uintptr_t)pkt;
        p[2] = word[0];   // pkt[+8] = word1 (V1)
        p[4] = word[1];   // pkt[+0x10] = word2 (V2)
        p[6] = word[2];   // pkt[+0x18] = word3 (V3)
        p[8] = word[3];   // pkt[+0x20] = word4 (V4)
        p[1] = p4;        // pkt[+4] = param_4
        p[3] = p7;        // pkt[+0xc] = param_7
        p[5] = p10;       // pkt[+0x14] = param_10
        p[7] = p13;       // pkt[+0x1c] = param_13
        if (s_winAddCommonPacketDirect)
            s_winAddCommonPacketDirect(win, 2, (uint32_t)(uint32_t)p13);
    }
}

}  // namespace gfx
}  // namespace dgf
