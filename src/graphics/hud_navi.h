// hud_navi.h - the navi strip (the "forecast of the next events" column on the
// left of the cab HUD), clean-room port of the original's placers.
//
// Placed so far: the teitsu belt (teitsu type 2, inlined in _put_eventtrigger)
// and the "restriction ends" marker (_put_limitend). The other placers, the walk
// and the lifecycle follow in later commits.
//
//   0x1d4c0c-0x1d4e4c (BN, inline in _put_eventtrigger 0x1d49bc): the belt.
//   static data: beltobjpat 0x5bdd10 (3 rows of 28 bytes), sp 0x5bdd68 (48
//   bytes), __drawline::p 0x5bdb60 (poly template, flags 0x1000).
//   0x1d4304 (BN, _put_limitend; Ghidra 0x1d4305): sp 0x5bdbe0 (48 bytes),
//   zsorttbl 0x429bd8 (4 rows of 7 words, row stride 0x1c).
//
// Units: the strip spans 0..R metres, R = 100*n + 100 with n = max(2, judge
// navi index). Y11 = ay + 11 + E(d), E(d) = ((R - trunc(d)) * 152) / R with a
// parity fixup. Sprites use the 0x1d4c0c-0x1d4e4c geometry verbatim.
#pragma once

#include <cstdlib>

#include "hud_common.h"

namespace dgf {
namespace hudsp {

// The line poly the original draws its navi lines with (__drawline::p, BN
// 0x5bdb60, 19 words = 0x4c bytes). w[i] is the word at +0x04*i: w[0] flags
// 0x1000, w[1] prio, w[2]/w[3] x0/y-1, w[4] colour, w[5]/w[6] x1/y-1,
// w[8]/w[9] x0/y+1, w[11]/w[12] x1/y+1 (BN 0x1d4d84-0x1d4e48).
struct NaviLinePoly {
    uint32_t w[19];
};
static_assert(sizeof(NaviLinePoly) == 0x4c, "NaviLinePoly is 0x4c bytes");

// The belt rows (BN 0x5bdd10 beltobjpat, 28 bytes each): dx, dy, tex, len, r, g, b.
// Row 0 for n other than 2 and 3 (0x5bdd10), row 1 for n == 3 (0x5bdd2c), row 2
// for n == 2 (0x5bdd48).
struct NaviBeltRow {
    int32_t dx, dy, tex, len, r, g, b;
};
inline constexpr NaviBeltRow kNaviBeltRows[3] = {
    {77, 11, 0x23, 61, 126, 198, 184},  // BN 0x5bdd10: dx 77, dy 11, tex 0x23, len 61, rgb 7e c6 b8
    {77, 11, 0x24, 61, 126, 198, 184},  // BN 0x5bdd2c (n == 3): tex 0x24
    {77, 11, 0x25, 61, 126, 198, 184},  // BN 0x5bdd48 (n == 2): tex 0x25
};

// E(d) with the parity fixup (BN 0x1d4c52-0x1d4cca): q = ((R - trunc(d)) * 152)
// / R; q > 0 and odd -> q - 1; q <= 0 and odd -> q + 1.
inline int naviEtrunc(int R, float d) {
    int q = ((R - static_cast<int>(d)) * 152) / R;  // BN 0x1d4c54 vcvt.s32.f32 (truncates); 0x1d4c52 movs #0x98 (152)
    if (q > 0) {
        if (q & 1) --q;                              // BN 0x1d4c8c lsls #0x1f; mi -> add #-1
    } else if (q & 1) {
        ++q;                                         // BN 0x1d4e76 lsls #0x1f; mi -> adds #1
    }
    return q;
}

// The z-order table (BN 0x429bd8: 4 rows of 7 words, row stride 0x1c). The row
// is counter/60 and a sprite's prio is row[col] + 0x41 (BN 0x1d4304: the plate
// takes col 4 at 0x429be8, the bow-tie col 5 at 0x429bec).
inline constexpr int32_t kNaviZsortTbl[4][7] = {
    {4, 3, 6, 5, 8, 7, 9},  // BN 0x429bd8
    {9, 8, 4, 3, 6, 5, 7},  // BN 0x429bf4
    {7, 6, 9, 8, 4, 3, 5},  // BN 0x429c10
    {5, 4, 7, 6, 9, 8, 3},  // BN 0x429c2c
};
inline int naviZ(int counter, int col) {
    return kNaviZsortTbl[counter / 60][col] + 0x41;  // BN 0x1d4304 counter/0x3c * 0x1c; add #0x41
}

// The height of a placed sprite: the texture head's short at +4 (BN 0x1d4d24
// ldrsh [head,#4]; the same read in 0x1d4304 at 0x1d4376-0x1d43a2).
inline int naviHeightOf(const void* rec) {
    const uint16_t* hd = recHead(rec);
    return hd ? static_cast<int16_t>(hd[2]) : 0;  // BN 0x1d4d24 ldrsh [head,#4]
}

// The marker clip (BN 0x1d4d1e-0x1d4d64; the same statements in _put_limitend
// BN 0x1d4304). half = h0/2 of the texture. Top clip when y <= half+0x8b:
// y' = half+0x8c, v (+0x2c) = y'-y, h (+0x24) = max(0, h0-(y'-y)), y (+0x1c) = y'.
// Bottom clip when 0x13b-half < y: h = max(0, h0-(y+half-0x13a)). Returns y.
inline int naviClipSprite(void* rec, int h0) {
    int y = RI(rec, 0x1c);                                  // BN 0x1d4d1e ldr r4,[r0,#0x1c]
    const int half = h0 / 2;                                // BN 0x1d4d28-0x1d4d2c: (h + (h>>31)) >> 1 == h/2
    int h = h0;
    if (y <= half + 0x8b) {                                 // BN 0x1d4d2e add #0x8b; 0x1d4d32 cmp; blt skips
        const int yp = half + 0x8c;                         // BN 0x1d4d38 add r1,r2,#0x8c
        WI(rec, 0x2c, yp - y);                              // BN 0x1d4d40 str r4,[r0,#0x2c] (v = y'-y)
        h = h0 - (yp - y);                                  // BN 0x1d4d42 subs r4,r3,r4
        if (h < 0) h = 0;                                   // BN 0x1d4d44 it mi; movs r4,#0
        y = yp;                                             // BN 0x1d4d3e str r1,[r0,#0x1c]
        WI(rec, 0x1c, y);                                   // BN 0x1d4d3e str r1,[r0,#0x1c] (y = y')
        WI(rec, 0x24, h);                                   // BN 0x1d4d48 str r4,[r0,#0x24]
    }
    if (0x13b - half < y) {                                 // BN 0x1d4d4a-0x1d4d52 (rsb #0x13a; adds #1; bge skips)
        h = h0 - (y + half - 0x13a);                        // BN 0x1d4d54-0x1d4d5a: sub #0x13a; add; subs
        if (h < 0) h = 0;                                   // BN 0x1d4d60 itt lt; movs #0
        WI(rec, 0x24, h);                                   // BN 0x1d4d5e str r3,[r0,#0x24]
    }
    return y;
}

// The belt (BN 0x1d4c0c-0x1d4e4c). The caller has checked the window
// -325 <= rel < R + 75 (BN 0x1d4c0c-0x1d4c2c). (ax, ay) is the strip anchor
// (**move+0x14, **move+0x18); alpha is the 0..0x80 byte (BN 0x1d4b70 lsl #0x18).
inline void naviPutBelt(int n, int R, int ax, int ay, float rel, uint32_t alpha) {
    const int row = (n == 2) ? 2 : ((n == 3) ? 1 : 0);             // BN 0x1d4c2e cmp #2; 0x1d4c38 cmp #3
    const NaviBeltRow& pat = kNaviBeltRows[row];
    const int off = (n == 2) ? -62 : ((n == 3) ? -46 : -38);       // BN 0x1d4e66 mvn #0x3d; 0x1d4c3c mvn #0x2d; 0x1d4c40 mvn #0x25
    const uint32_t a24 = alpha << 24;                              // BN 0x1d4b70 lsl r11, r8, #0x18
    const int x = ax + pat.dx;                                     // BN 0x1d4c5c ldr r3,[r12]; add r3,r2
    const int y1 = ay + pat.dy + naviEtrunc(R, rel);               // BN 0x1d4c7c-0x1d4c98: Y11(rel)
    const int y2 = ay + pat.dy + naviEtrunc(R, rel + 225.0f);      // BN 0x1d4c94 vadd.f32 #225.0 (0x43610000); 0x1d4cca: Y11(rel+225)

    // The belt sprite (BN 0x1d4cce-0x1d4d18): flags 0x8000, prio 0x42, colour 0x808080 | alpha.
    RegSprite sp = {0x8000u, 0x42, x, y1 + off,   // BN 0x1d4cce flags 0x8000 (sp+0), prio 0x42 (sp+4)
                    static_cast<int32_t>((0x808080u & 0xffffffu) | a24),   // BN 0x5bdd78 (0x808080 template, BN 0x5bdd68)
                    0, -999, -999, 0x1000, 0x1000, 0};                      // BN 0x5bdd68..0x5bdd98 template
    void* rec = entrySprite1(nullptr, headMem(pat.tex), &sp);              // BN 0x1d4d0e getTxmDatHead; 0x1d4d18 entrySprite1
    if (!rec) return;                                                       // the original dereferences null here (pool full)
    naviClipSprite(rec, naviHeightOf(rec));                                 // BN 0x1d4d1e-0x1d4d64 clip

    // The two edge lines (BN 0x1d4d66-0x1d4e48): each visible only when
    // (unsigned)(y - 0x8c) <= 0xae, using the unclipped Y11 values; prio 0x43.
    const uint32_t colour = static_cast<uint32_t>(pat.r) |
                            (static_cast<uint32_t>(pat.g) << 8) |
                            (static_cast<uint32_t>(pat.b) << 16) | a24;     // BN 0x1d4d84-0x1d4da2 (r | g<<8 | b<<16 | a<<24)
    const int len = pat.len;                                               // BN 0x1d4d6c ldr r1,[r12,#0xc] (61)
    const auto drawEdge = [&](int yl) {
        if (static_cast<unsigned>(yl - 0x8c) > 0xaeu) return;              // BN 0x1d4d70 sub #0x8c; 0x1d4d78 cmp #0xae; bhi
        NaviLinePoly p = {};
        p.w[0] = 0x1000u;                                                  // BN 0x5bdb60 flags (template)
        p.w[1] = 0x42u + 1u;                                               // BN 0x1d4d8a adds r2,#1 (sprite prio 0x42 + 1)
        p.w[2] = static_cast<uint32_t>(x - len);                           // BN 0x1d4d9c subs r5,r4,r1: x0 = x - len
        p.w[3] = static_cast<uint32_t>(yl - 1);                            // BN 0x1d4da8 add r4,lr,#-1: y - 1
        p.w[4] = colour;                                                   // BN 0x1d4da8-0x1d4da8 str r3,[r10,#0x40]
        p.w[5] = static_cast<uint32_t>(x);                                 // BN 0x1d4db0 x1 = x
        p.w[6] = p.w[3];                                                   // BN 0x1d4dbc str r4,[r10,#0x48]: y - 1 again
        p.w[8] = p.w[2];                                                   // BN 0x1d4dd2 str r5,[r10,#0x50]: x0 again
        p.w[9] = static_cast<uint32_t>(yl + 1);                            // BN 0x1d4db2 adds r2,#1: y + 1
        p.w[11] = p.w[5];                                                  // BN 0x1d4dc2 str r3,[r10,#0x5c]: x1 again
        p.w[12] = p.w[9];                                                  // BN 0x1d4dca str r2,[r10,#0x60]: y + 1 again
        entryFastBox1(nullptr, &p);                                        // BN 0x1d4dd6 entryFastBox1(0, __drawline::p)
    };
    drawEdge(y1);                                                          // BN 0x1d4d70 (first edge, Y11(rel))
    drawEdge(y2);                                                          // BN 0x1d4df6 (second edge, Y11(rel+225))
}

// _put_limitend (BN 0x1d4304; Ghidra 0x1d4305): the "restriction ends" marker.
// A 32x16 plate (tex 0x20) at (ax+48, Y11) with prio Z4, a bow-tie (tex 0x1f) at
// the same point with prio Z5 and its four quad colours set to rgb 0x181818 (the
// alpha byte is kept), and a connector line from ax+20 to ax+48 at Y11 (colour
// 0xbdc5ae, prio Z5+1). Y11 = ay + 11 + E(d). The line is drawn only when
// (unsigned)(Y11 - 0x8c) <= 0xae (BN 0x1d455e bhi). A pool-full sprite skips the
// placer (the original dereferences null there).
inline void naviPutLimitEnd(int R, int ax, int ay, float d, uint32_t alpha, int counter) {
    const uint32_t a24 = alpha << 24;                                          // BN 0x1d4304 lsl arg3, #0x18
    const int x = ax + 48;                                                     // BN 0x1d4304 iVar7 + 0x30 (ax+48)
    const int y11 = ay + 11 + naviEtrunc(R, d);                                // BN 0x1d4304 ay+0xb+E (the idiv and parity fixup of E)
    const int z4 = naviZ(counter, 4);                                          // BN 0x1d4304 DAT_00429be8 + counter/60*0x1c, +0x41
    const int z5 = naviZ(counter, 5);                                          // BN 0x1d4304 DAT_00429bec + counter/60*0x1c, +0x41

    // The plate (BN 0x1d4304 getTxmDatHead(gamespman, 0x20); entrySprite1; sp flags 0x8000).
    RegSprite sp = {0x8000u, z4, x, y11,                                       // BN 0x1d4304 sp+0 0x8000, sp+4 Z4, sp+8 x, sp+0xc Y11
                    static_cast<int32_t>((0x808080u & 0xffffffu) | a24),       // BN 0x5bdbe0 template colour 0x80808080 (rgb kept)
                    0, -999, -999, 0x1000, 0x1000, 0};                          // BN 0x5bdbe0..0x5bdc0f template (48 bytes)
    void* plate = entrySprite1(nullptr, headMem(0x20), &sp);                   // BN 0x1d4304 getTxmDatHead(gamespman, 0x20)
    if (!plate) return;
    naviClipSprite(plate, naviHeightOf(plate));                                // BN 0x1d4304 clip (same statements as belt)

    // The bow-tie (BN 0x1d4304 getTxmDatHead(gamespman, 0x1f); entrySprite1; prio Z5).
    sp.field04 = z5;                                                           // BN 0x1d4304 sp+4 = Z5 (DAT_00429bec)
    void* bow = entrySprite1(nullptr, headMem(0x1f), &sp);                     // BN 0x1d4304 getTxmDatHead(gamespman, 0x1f)
    if (!bow) return;
    static const uint32_t kQuadColourOff[4] = {0x30, 0x38, 0x40, 0x48};       // BN 0x1d4304 the four quad colour words
    for (uint32_t off : kQuadColourOff)
        WU(bow, off, (RU(bow, off) & 0xff000000u) | 0x181818u);                // BN 0x1d4304 (word & 0xff000000) | 0x181818
    naviClipSprite(bow, naviHeightOf(bow));                                    // BN 0x1d4304 clip (bow-tie)

    // The connector line (BN 0x1d4304 tail: __drawline::p 0x5bdb60, prio Z5+1).
    if (static_cast<unsigned>(y11 - 0x8c) > 0xaeu) return;                    // BN 0x1d455e bhi (unsigned compare)
    NaviLinePoly p = {};
    p.w[0] = 0x1000u;                                                          // BN 0x5bdb60 flags (template)
    p.w[1] = static_cast<uint32_t>(z5 + 1);                                    // BN 0x1d4304 data_5bdb64 = Z5 + 1
    p.w[2] = static_cast<uint32_t>(ax + 20);                                   // BN 0x1d4304 data_5bdb68 = ax + 0x14
    p.w[3] = static_cast<uint32_t>(y11 - 1);                                   // BN 0x1d4304 data_5bdb6c = Y11 - 1
    p.w[4] = 0xbdc5aeu | a24;                                                  // BN 0x1d4304 data_5bdb70 = 0xbdc5ae | arg3<<24
    p.w[5] = static_cast<uint32_t>(x);                                         // BN 0x1d4304 data_5bdb74 = ax + 0x30
    p.w[6] = static_cast<uint32_t>(y11 - 1);                                   // BN 0x1d4304 data_5bdb78 = Y11 - 1
    p.w[8] = static_cast<uint32_t>(ax + 20);                                   // BN 0x1d4304 data_5bdb80 = ax + 0x14
    p.w[9] = static_cast<uint32_t>(y11 + 1);                                   // BN 0x1d4304 data_5bdb84 = Y11 + 1
    p.w[11] = static_cast<uint32_t>(x);                                        // BN 0x1d4304 data_5bdb8c = ax + 0x30
    p.w[12] = static_cast<uint32_t>(y11 + 1);                                  // BN 0x1d4304 data_5bdb90 = Y11 + 1
    entryFastBox1(nullptr, &p);                                                // BN 0x1d4304 tailcall entryFastBox1
}

// lineobjpat (BN 0x5bdc70, 4 rows of 28 bytes): dx, dy, tex, len, r, g, b. The style
// argument of _put_lineobj selects the row (BN 0x1d4868: r3 = style * 0x1c).
struct NaviLineRow {
    int32_t dx, dy, tex, len, r, g, b;
};
inline constexpr NaviLineRow kNaviLineObjRows[4] = {
    {74, 11, 0x27, 54, 237, 190, 65},   // BN 0x5bdc70: style 0 (orange, the stop mark)
    {74, 11, 0x26, 54, 126, 198, 184},  // BN 0x5bdc8c: style 1 (teal, the pass mark)
    {77, 11, 0x21, 61, 237, 190, 65},   // BN 0x5bdca8: style 2 (orange, the teitsu pill 0x21)
    {77, 11, 0x22, 61, 126, 198, 184},  // BN 0x5bdcc4: style 3 (teal, the teitsu pill 0x22)
};

// _put_lineobj (BN 0x1d4868; Ghidra 0x1d4869): a station marker and its connector
// line. The sprite sits at (ax+dx, Y) with prio 0x42 (template 0x5bdce0); the line
// runs from x-len to x at Y with prio 0x43. Y = ay + dy + E(d). The sprite is
// clipped as the belt's; the line is drawn only when (unsigned)(Y - 0x8c) <= 0xae.
inline void naviPutLineObj(int style, int R, int ax, int ay, float d, uint32_t alpha) {
    const NaviLineRow& row = kNaviLineObjRows[style];                          // BN 0x1d4868 r3 = arg1 * 0x1c
    const uint32_t a24 = alpha << 24;                                          // BN 0x1d4868 lsl arg4, #0x18
    const int x = ax + row.dx;                                                 // BN 0x1d4868 **(move+0x14) + [row+0]
    const int y = ay + row.dy + naviEtrunc(R, d);                              // BN 0x1d4868 **(move+0x18) + [row+4] + E
    RegSprite sp = {0x8000u, 0x42, x, y,                                       // BN 0x1d4868 flags 0x8000 (sp+0), prio 0x42 (sp+4)
                    static_cast<int32_t>((0x808080u & 0xffffffu) | a24),       // BN 0x5bdce0 template colour 0x80808080 (rgb kept)
                    0, -999, -999, 0x1000, 0x1000, 0};                         // BN 0x5bdce0..0x5bdd0f template (48 bytes)
    void* rec = entrySprite1(nullptr, headMem(row.tex), &sp);                  // BN 0x1d4868 getTxmDatHead(gamespman, [row+8]); entrySprite1
    if (!rec) return;
    naviClipSprite(rec, naviHeightOf(rec));                                    // BN 0x1d4868 clip (the belt's statements)
    if (static_cast<unsigned>(y - 0x8c) > 0xaeu) return;                       // BN 0x1d496a bhi (unsigned compare)
    const uint32_t colour = (static_cast<uint32_t>(row.b) << 16) |             // BN 0x1d4868 data_5bdb70 = b<<16 | g<<8 | r | a<<24
                            (static_cast<uint32_t>(row.g) << 8) |
                            static_cast<uint32_t>(row.r) | a24;
    NaviLinePoly p = {};
    p.w[0] = 0x1000u;                                                          // BN 0x5bdb60 flags (template)
    p.w[1] = 0x42u + 1u;                                                       // BN 0x1d4868 data_5bdb64 = data_5bdce4 + 1 (0x42 + 1)
    p.w[2] = static_cast<uint32_t>(x - row.len);                               // BN 0x1d4868 data_5bdb68 = x - [row+0xc]
    p.w[3] = static_cast<uint32_t>(y - 1);                                     // BN 0x1d4868 data_5bdb6c = Y - 1
    p.w[4] = colour;                                                           // BN 0x1d4868 data_5bdb70 = colour word
    p.w[5] = static_cast<uint32_t>(x);                                         // BN 0x1d4868 data_5bdb74 = x
    p.w[6] = static_cast<uint32_t>(y - 1);                                     // BN 0x1d4868 data_5bdb78 = Y - 1
    p.w[8] = static_cast<uint32_t>(x - row.len);                               // BN 0x1d4868 data_5bdb80 = x - len
    p.w[9] = static_cast<uint32_t>(y + 1);                                     // BN 0x1d4868 data_5bdb84 = Y + 1
    p.w[11] = static_cast<uint32_t>(x);                                        // BN 0x1d4868 data_5bdb8c = x
    p.w[12] = static_cast<uint32_t>(y + 1);                                    // BN 0x1d4868 data_5bdb90 = Y + 1
    entryFastBox1(nullptr, &p);                                                // BN 0x1d4868 tailcall entryFastBox1
}

// The aspect group of a signal (BN 0x1d45b4): r0 = choiceSinal(sig+8), or 0 when the trigger has no signal.
// Groups: {-1, 0} -> 0, {1, 2, 3} -> 1, {4, 5, 6} -> 2, from the bit tests of 1 << (aspect+1) against 0xe0,
// 0x1c and 3 (BN 0x1d45b4; Ghidra 0x1d45b5 the same bits). The original indexes sigpat with the raw value
// outside [-1, 6]; the port uses group 0 there (not reached by the choiceSinal range).
inline int naviSignalBucket(int aspect) {
    if (aspect < -1 || aspect > 6) return 0;                    // BN 0x1d45b4 cmp: r0 + 1 <= 7 (Ghidra iVar8 + 1U < 8)
    const int bit = 1 << (aspect + 1);                          // BN 0x1d45b4 1 << (r0 + 1)
    if (bit & 0xe0) return 2;                                   // BN 0x1d45b4 tst #0xe0 -> 2
    if (bit & 0x1c) return 1;                                   // BN 0x1d45b4 tst #0x1c -> 1
    return 0;                                                   // BN 0x1d45b4 tst #3 -> 0 (the remaining bits 1 and 2)
}

// The aspect _put_signal reads (Ghidra 0x1d45b4: the calls at 0x1d46a2 getTriggerSignal and 0x1d46aa choiceSinal): getTriggerSignal(event->source_rail_trig) 0x1bcc2c scans the runtime signal table (0x1c-byte slots, the scan ends at the
// first slot whose +0x14 word is 0) for the slot whose EVENT_TAG (+0x18) has the same source RAIL_TRIG; choiceSinal(slot + 8) 0x1bcf08 = max(+8, +0xc, +0x10) with 5 / 6 read as 4; no slot -> 0. The slot
// table is the ATS signal records (initSignal 0x1bc6d8 / setSigEventPointTop 0x1bc740: the records of evtsys::AtsSigState, +0x14 = `chain`, +0x18 = `ev`, the group-0 index of the event). The port used group 0
// (green) for every signal on the strip ("no signal-state table yet"): the original's strip shows the red lamp of the stop station's signal (aspect 4 = ac, the stop signal of the next stop station)
// where the port showed green (coverage census 2026-11-12, Tokaido 45 fz12 and Chuo 23 fz11 stop approaches). DGF_NAVI_SIGNAL=0 opts out.
inline bool naviSignalKnob() {
    static const bool on = [] { const char* e = std::getenv("DGF_NAVI_SIGNAL"); return !(e && e[0] == '0'); }();
    return on;
}
inline int naviSignalAspect(int groupIdx) {
    return naviSignalKnob() ? evtsys::atsSignalAspectOfEvent(groupIdx) : 0;
}

// sigpat (BN 0x429c94): {dy, tex} per aspect group, read from the binary.
struct NaviSigPat {
    int32_t dy, tex;
};
inline constexpr NaviSigPat kNaviSigPat[3] = {
    {-6, 0x2c},  // BN 0x429c94: group 0 (green)
    {0, 0x2e},   // BN 0x429c9c: group 1 (yellow)
    {8, 0x2d},   // BN 0x429ca4: group 2 (red)
};

// _put_signal (BN 0x1d45b4; Ghidra 0x1d45b5): a signal post (tex 0x2b, prio 0x43) at (ax+25, Y10), and the live
// aspect icon of group `bucket` (tex and dy from sigpat, flags 0x40008000, prio 0x42) at (ax+23, Y10+dy).
// Y10 = ay + 10 + E(d). The signal draws no connector line.
inline void naviPutSignal(int R, int ax, int ay, float d, uint32_t alpha, int bucket) {
    const uint32_t a24 = alpha << 24;                                          // BN 0x1d45b4 lsl arg4, #0x18
    const int y10 = ay + 10 + naviEtrunc(R, d);                                // BN 0x1d45b4 r7 + 0xa + E
    RegSprite post = {0x8000u, 0x43, ax + 25, y10,                             // BN 0x1d45b4 flags 0x8000 (sp+0), prio 0x43 (sp+4), x = ax+0x19 (sp+8), y = Y10 (sp+0xc)
                      static_cast<int32_t>((0x808080u & 0xffffffu) | a24),     // BN 0x5bdc10 template colour 0x80808080 (rgb kept)
                      0, -999, -999, 0x1000, 0x1000, 0};                       // BN 0x5bdc10..0x5bdc3f template (48 bytes)
    void* post_rec = entrySprite1(nullptr, headMem(0x2b), &post);              // BN 0x1d45b4 getTxmDatHead(gamespman, 0x2b); entrySprite1
    if (!post_rec) return;
    naviClipSprite(post_rec, naviHeightOf(post_rec));                          // BN 0x1d45b4 clip (the belt's statements)

    const NaviSigPat& sg = kNaviSigPat[bucket];                                // BN 0x1d45b4 sigpat + (group << 3)
    RegSprite asp = {0x40008000u, 0x42, ax + 23, y10 + sg.dy,                  // BN 0x1d45b4 flags 0x40008000 (sp+0), prio 0x42 (sp+4), x = ax+0x17 (sp+8), y = Y10+dy (sp+0xc)
                     static_cast<int32_t>((0x808080u & 0xffffffu) | a24),      // BN 0x5bdc10 template colour, alpha in the top byte
                     0, -999, -999, 0x1000, 0x1000, 0};                        // BN 0x5bdc10 template (48 bytes)
    void* asp_rec = entrySprite1(nullptr, headMem(sg.tex), &asp);             // BN 0x1d45b4 getTxmDatHead(gamespman, sigpat+4)
    if (!asp_rec) return;
    naviClipSprite(asp_rec, naviHeightOf(asp_rec));                            // BN 0x1d45b4 clip (aspect)
}

// The digit offsets of the speed readout (BN 0x429c6c, read from the binary): the row for ndig digits gives the
// x offset of each digit, least significant first. Row 0 = {1} at 0x429c70; row 1 = {6, -4} at 0x429c7c;
// row 2 = {9, 0, -7} at 0x429c88.
inline constexpr int32_t kNaviDigitOff[3][3] = {
    {1, 0, 0},   // BN 0x429c70 (one digit)
    {6, -4, 0},  // BN 0x429c7c, 0x429c80 (two digits)
    {9, 0, -7},  // BN 0x429c88, 0x429c8c, 0x429c90 (three digits)
};

// _put_limit (BN 0x1d3fb4; Ghidra 0x1d3fb5): the speed-limit marker. A 32x16 plate (tex 0x20, prio Z0) at
// (ax+48, Y11); the limit v = (type-0x34)*5 km/h as 1 to 3 digits (tex 0x15+digit, prio Z1, quad colours rgb
// 0x181818 with the alpha kept), least significant first; and a line from ax+20 to ax+48 at Y11 (colour
// 0xbdc5ae, prio Z1+1), drawn only when (unsigned)(Y11-0x8c) <= 0xae. Y11 = ay+11+E(d). The type is the signed
// 16-bit field at +8 (BN 0x1d40e0 ldrsh).
inline void naviPutLimit(int R, int ax, int ay, int type, float d, uint32_t alpha, int counter) {
    const uint32_t a24 = alpha << 24;                                          // BN 0x1d3fb4 lsl arg4, #0x18
    const int y11 = ay + 11 + naviEtrunc(R, d);                                // BN 0x1d3fe8 add r7,#0xb; E
    const int x = ax + 48;                                                     // BN 0x1d3fb4 r5 + 0x30 (ax+48)
    const int z0 = naviZ(counter, 0);                                          // BN 0x1d4072 zsorttbl row, col 0 (0x429bd8), +0x41
    const int z1 = naviZ(counter, 1);                                          // BN 0x1d3fb4 zsorttbl col 1 (0x429bdc), +0x41
    RegSprite sp = {0x8000u, z0, x, y11,                                       // BN 0x1d3fb4 flags 0x8000 (sp+0), prio Z0 (sp+4), x (sp+8), y (sp+0xc)
                    static_cast<int32_t>((0x808080u & 0xffffffu) | a24),       // BN 0x5bdbb0 template colour 0x80808080 (rgb kept)
                    0, -999, -999, 0x1000, 0x1000, 0};                         // BN 0x5bdbb0..0x5bdbdf template (48 bytes)
    void* plate = entrySprite1(nullptr, headMem(0x20), &sp);                   // BN 0x1d4080 getTxmDatHead(gamespman, 0x20); 0x1d408c entrySprite1
    if (!plate) return;
    naviClipSprite(plate, naviHeightOf(plate));                                // BN 0x1d4090-0x1d40e0 clip (the belt's statements)

    const int v = (type - 0x34) * 5;                                           // BN 0x1d40e0 ldrsh [type,#8]; sub #0x34; x5 (add lsl #2)
    const int ndig = (v > 0x63) ? 3 : ((v >= 0xa) ? 2 : 1);                    // BN 0x1d40ec cmp #0x63; bgt; 0x1d40f4 cmp #0xa; ge
    sp.field04 = z1;                                                           // BN 0x1d3fb4 data_5bdbb4 = Z1 (col 1 + 0x41)
    int rest = v;
    for (int k = 0; k < ndig; ++k) {
        sp.field08 = x + kNaviDigitOff[ndig - 1][k];                           // BN 0x1d3fb4 data_5bdbb8 = off + ax + 48
        void* dig = entrySprite1(nullptr, headMem(rest % 10 + 0x15), &sp);     // BN 0x1d3fb4 getTxmDatHead(gamespman, v%10 + 0x15)
        rest /= 10;                                                            // BN 0x1d3fb4 v /= 10 after each digit
        if (!dig) return;
        static const uint32_t kQuadColourOff[4] = {0x30, 0x38, 0x40, 0x48};   // BN 0x1d3fb4 the four quad colour words
        for (uint32_t off : kQuadColourOff)
            WU(dig, off, (RU(dig, off) & 0xff000000u) | 0x181818u);            // BN 0x1d3fb4 rgb 0x181818, alpha kept
        naviClipSprite(dig, naviHeightOf(dig));                                // BN 0x1d3fb4 clip (the digit's statements)
    }

    // The connector line (BN 0x1d3fb4 tail, __drawline::p 0x5bdb60, prio Z1+1).
    if (static_cast<unsigned>(y11 - 0x8c) > 0xaeu) return;                    // BN 0x1d42a2 bhi (unsigned compare)
    NaviLinePoly p = {};
    p.w[0] = 0x1000u;                                                          // BN 0x5bdb60 flags (template)
    p.w[1] = static_cast<uint32_t>(z1 + 1);                                    // BN 0x1d3fb4 data_5bdbb4 + 1 (Z1 + 1)
    p.w[2] = static_cast<uint32_t>(ax + 20);                                   // BN 0x1d3fb4 data_5bdb68 = ax + 0x14
    p.w[3] = static_cast<uint32_t>(y11 - 1);                                   // BN 0x1d3fb4 data_5bdb6c = Y11 - 1
    p.w[4] = 0xbdc5aeu | a24;                                                  // BN 0x1d3fb4 data_5bdb70 = 0xbdc5ae | arg4<<24
    p.w[5] = static_cast<uint32_t>(x);                                         // BN 0x1d3fb4 data_5bdb74 = ax + 0x30
    p.w[6] = static_cast<uint32_t>(y11 - 1);                                   // BN 0x1d3fb4 data_5bdb78 = Y11 - 1
    p.w[8] = static_cast<uint32_t>(ax + 20);                                   // BN 0x1d3fb4 data_5bdb80 = ax + 0x14
    p.w[9] = static_cast<uint32_t>(y11 + 1);                                   // BN 0x1d3fb4 data_5bdb84 = Y11 + 1
    p.w[11] = static_cast<uint32_t>(x);                                        // BN 0x1d3fb4 data_5bdb8c = ax + 0x30
    p.w[12] = static_cast<uint32_t>(y11 + 1);                                  // BN 0x1d3fb4 data_5bdb90 = Y11 + 1
    entryFastBox1(nullptr, &p);                                                // BN 0x1d3fb4 tailcall entryFastBox1
}

// The digit offsets of the ATC readout (BN 0x429c44, read from the binary): the same shape as the limit table,
// one row per digit count. Row 0 = {1} at 0x429c48; row 1 = {6, -4} at 0x429c54, 0x429c58; row 2 = {9, 0, -7}
// at 0x429c60, 0x429c64, 0x429c68.
inline constexpr int32_t kNaviAtcDigitOff[3][3] = {
    {1, 0, 0},   // BN 0x429c48 (one digit)
    {6, -4, 0},  // BN 0x429c54, 0x429c58 (two digits)
    {9, 0, -7},  // BN 0x429c60, 0x429c64, 0x429c68 (three digits)
};

// _put_atclimit (BN 0x1d3c54; Ghidra 0x1d3c55): the ATC speed-limit marker. A yellow 0x13 plate (prio Z2) at
// (ax+48, Y11); the ATC limit v as 1 to 3 digits (tex 0x15+digit, prio Z3, quad colours rgb 0x181818 with the
// alpha kept), least significant first; and a line from ax+20 to ax+48 at Y11 (colour 0x22c4ce, prio Z3+1),
// drawn only when (unsigned)(Y11-0x8c) <= 0xae. Y11 = ay+11+E(d). The caller supplies v = (int)getAtcLimit(tag)
// (the float truncated to int, BN 0x1d3d90 vcvt.s32.f32).
inline void naviPutAtcLimit(int R, int ax, int ay, int v, float d, uint32_t alpha, int counter) {
    const uint32_t a24 = alpha << 24;                                          // BN 0x1d3c54 lsl arg4, #0x18
    const int y11 = ay + 11 + naviEtrunc(R, d);                                // BN 0x1d3c54 ay+0xb+E
    const int x = ax + 48;                                                     // BN 0x1d3c54 r5 + 0x30 (ax+48)
    const int z2 = naviZ(counter, 2);                                          // BN 0x1d3c54 zsorttbl col 2 (0x429be0), +0x41
    const int z3 = naviZ(counter, 3);                                          // BN 0x1d3c54 zsorttbl col 3 (0x429be4), +0x41
    RegSprite sp = {0x8000u, z2, x, y11,                                       // BN 0x1d3c54 flags 0x8000 (sp+0), prio Z2 (sp+4), x (sp+8), y (sp+0xc)
                    static_cast<int32_t>((0x808080u & 0xffffffu) | a24),       // BN 0x5bdb30 template colour 0x80808080 (rgb kept)
                    0, -999, -999, 0x1000, 0x1000, 0};                         // BN 0x5bdb30..0x5bdb5f template (48 bytes)
    void* plate = entrySprite1(nullptr, headMem(0x13), &sp);                   // BN 0x1d3c54 getTxmDatHead(gamespman, 0x13); entrySprite1
    if (!plate) return;
    naviClipSprite(plate, naviHeightOf(plate));                                // BN 0x1d3c54 clip (the belt's statements)

    const int ndig = (v > 0x63) ? 3 : ((v >= 0xa) ? 2 : 1);                    // BN 0x1d3c54 cmp #0x63 (bgt); cmp #0xa (ge)
    sp.field04 = z3;                                                           // BN 0x1d3c54 data_5bdb34 = Z3 (col 3 + 0x41)
    int rest = v;
    for (int k = 0; k < ndig; ++k) {
        sp.field08 = x + kNaviAtcDigitOff[ndig - 1][k];                        // BN 0x1d3c54 data_5bdb38 = off + ax + 48
        void* dig = entrySprite1(nullptr, headMem(rest % 10 + 0x15), &sp);     // BN 0x1d3c54 getTxmDatHead(gamespman, v%10 + 0x15)
        rest /= 10;                                                            // BN 0x1d3c54 v /= 10 after each digit
        if (!dig) return;
        static const uint32_t kQuadColourOff[4] = {0x30, 0x38, 0x40, 0x48};   // BN 0x1d3c54 the four quad colour words
        for (uint32_t off : kQuadColourOff)
            WU(dig, off, (RU(dig, off) & 0xff000000u) | 0x181818u);            // BN 0x1d3c54 rgb 0x181818, alpha kept
        naviClipSprite(dig, naviHeightOf(dig));                                // BN 0x1d3c54 clip (the digit's statements)
    }

    // The connector line (BN 0x1d3c54 tail, __drawline::p 0x5bdb60, prio Z3+1).
    if (static_cast<unsigned>(y11 - 0x8c) > 0xaeu) return;                    // BN 0x1d3f52 bhi (unsigned compare)
    NaviLinePoly p = {};
    p.w[0] = 0x1000u;                                                          // BN 0x5bdb60 flags (template)
    p.w[1] = static_cast<uint32_t>(z3 + 1);                                    // BN 0x1d3c54 data_5bdb34 + 1 (Z3 + 1)
    p.w[2] = static_cast<uint32_t>(ax + 20);                                   // BN 0x1d3c54 data_5bdb68 = ax + 0x14
    p.w[3] = static_cast<uint32_t>(y11 - 1);                                   // BN 0x1d3c54 data_5bdb6c = Y11 - 1
    p.w[4] = 0x22c4ceu | a24;                                                  // BN 0x1d3c54 data_5bdb70 = 0x22c4ce | arg4<<24
    p.w[5] = static_cast<uint32_t>(x);                                         // BN 0x1d3c54 data_5bdb74 = ax + 0x30
    p.w[6] = static_cast<uint32_t>(y11 - 1);                                   // BN 0x1d3c54 data_5bdb78 = Y11 - 1
    p.w[8] = static_cast<uint32_t>(ax + 20);                                   // BN 0x1d3c54 data_5bdb80 = ax + 0x14
    p.w[9] = static_cast<uint32_t>(y11 + 1);                                   // BN 0x1d3c54 data_5bdb84 = Y11 + 1
    p.w[11] = static_cast<uint32_t>(x);                                        // BN 0x1d3c54 data_5bdb8c = ax + 0x30
    p.w[12] = static_cast<uint32_t>(y11 + 1);                                  // BN 0x1d3c54 data_5bdb90 = Y11 + 1
    entryFastBox1(nullptr, &p);                                                // BN 0x1d3c54 tailcall entryFastBox1
}

// ── the navi state block and its lifecycle (BN 0x6d4ca0, _navisys) ───────────────────────────────────
// +0x00 state: 0 free, 1 init/hidden, 2 sliding in, 3 shown, 4 sliding out. +0x04 fade (0..0x80).
// +0x08 n (setNavi, min 2). +0x0c R = 100n+100 metres. +0x10 W = (int)(R*11.8421059f) (the dash period).
// +0x14 distPtr (&_DistNext). +0x18 attach. +0x1c move. +0x20..+0x38 slot[0..6]. +0x40 count = 7.
struct NaviHud {
    int state = 0;                   // BN 0x6d4ca0 (+0x00)
    int fade = 0;                    // BN 0x6d4ca4 (+0x04)
    int n = 2;                       // BN 0x6d4ca8 (+0x08)
    int R = 300;                     // BN 0x6d4cac (+0x0c)
    int W = 0;                       // BN 0x6d4cb0 (+0x10)
    const float* distPtr = nullptr;  // BN 0x6d4cb4 (+0x14)
    void* attach = nullptr;          // BN 0x6d4cb8 (+0x18)
    void* move = nullptr;            // BN 0x6d4cbc (+0x1c)
    void* slot[7] = {};              // BN 0x6d4cc0..0x6d4cd8 (+0x20..+0x38)
    int count = 7;                   // BN 0x6d4ce0 (+0x40)
};
inline NaviHud& naviHud() {
    static NaviHud m;
    return m;
}

// distoff (BN 0x429ba0): the readout value offset per n (n = 2..4 in practice).
inline constexpr int32_t kNaviDistOff[5] = {0, 0xc, 0x24, 0x3c, 0x54};  // BN 0x429ba0: {0, 12, 36, 60, 84}
// alphatbl (BN 0x429bb8): the alpha weight of each chrome slot.
inline constexpr int32_t kNaviAlphaTbl[7] = {0x50, 0x60, 0x6c, 0x60, 0x80, 0x80, 0x80};  // BN 0x429bb8

// The chrome slots of initNavi (BN 0x1d374c): texture, prio, and the attach offset (dx, dy).
struct NaviChromeSlot {
    int tex, prio, dx, dy;
};
inline constexpr NaviChromeSlot kNaviChrome[7] = {
    {0x26, 0x4d, 0, 0},        // BN 0x1d374c: slot 0, attach index 0
    {0x27, 0x41, 0, 0},        // BN 0x1d374c: slot 1, attach index 1
    {0x24, 0x4c, 0x13, 0xa3},  // BN 0x1d374c: slot 2, attach index 2
    {0x28, 0x4b, 0x13, 0},     // BN 0x1d374c: slot 3, attach index 3
    {0x25, 0x4b, 3, 0x9e},     // BN 0x1d374c: slot 4, attach index 4
    {0x25, 0x4b, 3, 0x52},     // BN 0x1d374c: slot 5, attach index 5
    {0x25, 0x4b, 3, 6},        // BN 0x1d374c: slot 6, attach index 6
};

// setNavi (BN 0x1d3738): n < 2 -> 2; the navi takes n and the DistNext pointer.
inline void naviSetNavi(NaviHud& m, int n, const float* distPtr) {
    if (n < 2) n = 2;                                // BN 0x1d3738 cmp #2 (movlt #2)
    m.n = n;                                         // BN 0x1d3738 data_6d4ca8 = arg1
    m.distPtr = distPtr;                             // BN 0x1d3738 data_6d4cb4 = arg2
}

// Cancel the navi's attach, move and slots (BN 0x1d374c, the same loop as freeNavi BN 0x1d39b4).
inline void naviCancelAll(NaviHud& m) {
    cancelSprAttach(&m.attach);                      // BN 0x1d374c cancelSprAttach(&data_6d4cb8)
    cancelSprMove(&m.move);                          // BN 0x1d374c cancelSprMove(&data_6d4cbc)
    for (int i = 0; i < 7; ++i)                      // BN 0x1d374c the loop over 0x6d4cc0..0x6d4cd8
        if (m.slot[i]) cancelSprite(&m.slot[i]);
}

// initNavi (BN 0x1d374c): cancel the old sprites; fade 0, count 7, state 1 (hidden); the attach is
// entrySprAttachID(-1, 0x2ad, 0x8a, 7) and its move a slowdown of 0.2 (BN 0x3e4ccccd); the chrome
// slots are entryFastSprite records (flags 0, so the pivot is the top-left) with colour 0x00808080
// (alpha 0 until procNavi); R = 100n+100; W = (int)((float)R * 11.8421059f), truncated (Ghidra 0x1d3936).
inline void naviInit(NaviHud& m) {
    naviCancelAll(m);
    m.fade = 0;                                                                // BN 0x1d374c data_6d4ca4 = 0
    m.count = 7;                                                               // BN 0x1d374c data_6d4ce0 = 7
    m.state = 1;                                                               // BN 0x1d374c navisys = 1
    m.attach = entrySprAttachID(-1, 0x2ad, 0x8a, 7);                           // BN 0x1d374c entrySprAttachID(-1, 0x2ad, 0x8a, 7)
    SprGroup* g = grp(m.attach);
    m.move = g ? entrySprMoveSlowdown(&g->base_x, &g->base_y, g->base_x, g->base_y, 0.2f)  // BN 0x1d374c (0.2f = 0x3e4ccccd)
               : nullptr;
    const int dOff = kNaviDistOff[m.n];                                        // BN 0x1d374c distoff[n] (0x429ba0 + 4n)
    RegSprite sp = {0u, 0x4d, 0, 0, static_cast<int32_t>(0x00808080u), 0,     // BN 0x5bdb00 template: colour 0x00808080 (alpha 0)
                    -999, -999, 0x1000, 0x1000, 0};                            // BN 0x5bdb00..0x5bdb2f template (crop -999, 0x1000, 0x1000)
    for (int i = 0; i < 7; ++i) {
        const NaviChromeSlot& c = kNaviChrome[i];
        sp.field04 = c.prio;                                                   // BN 0x1d374c data_5bdb04 = prio
        void* rec = entryFastSprite(nullptr, headBig(c.tex), &sp);             // BN 0x1d374c getTxmDatHead(data_6d4b98, tex); entryFastSprite
        m.slot[i] = rec;
        setSprAttach(m.attach, i, rec, c.dx, c.dy);                            // BN 0x1d374c setSprAttach(attach, i, slot, dx, dy)
        if (!rec) continue;
        switch (i) {
        case 3: WI(rec, 0x24, 0xb3); break;                                    // BN 0x1d374c slot3 h (+0x24) = 0xb3
        case 4: WI(rec, 0x24, 0xb); WI(rec, 0x2c, 0); break;                   // BN 0x1d374c slot4 h = 0xb, v (+0x2c) = 0
        case 5: WI(rec, 0x24, 0xb); WI(rec, 0x2c, dOff + 0xc); break;          // BN 0x1d374c slot5 h = 0xb, v = distoff[n] + 0xc
        case 6: WI(rec, 0x24, 0xb); WI(rec, 0x2c, dOff + 0x18); break;         // BN 0x1d374c slot6 h = 0xb, v = distoff[n] + 0x18
        default: break;
        }
    }
    m.R = 0x64 + m.n * 0x64;                                                   // BN 0x1d374c data_6d4cac = 0x64 + n*0x64
    m.W = static_cast<int>(static_cast<float>(m.R) * 11.8421059f);             // BN 0x1d374c (0x413d7944); vcvt.s32.f32 (Ghidra 0x1d3936)
}

// inNavi (BN 0x1d3958): from hidden (1) or sliding out (4), slide to (0x22d, 0x8a) and go to state 2.
inline void naviIn(NaviHud& m) {
    if (m.state != 1 && m.state != 4) return;                                  // BN 0x1d3958 navisys != 1 && != 4 -> return
    if (m.move) setSprMoveTo(m.move, 0x22d, 0x8a);                             // BN 0x1d3958 move target (0x22d, 0x8a), done 0
    m.state = 2;                                                               // BN 0x1d3958 navisys = 2
}

// outNavi (BN 0x1d3988): from sliding in (2) or shown (3), slide to (0x2ad, 0x8a) and go to state 4.
inline void naviOut(NaviHud& m) {
    if (static_cast<unsigned>(m.state - 2) > 1u) return;                       // BN 0x1d3988 navisys - 2 > 1 (unsigned)
    if (m.move) setSprMoveTo(m.move, 0x2ad, 0x8a);                             // BN 0x1d3988 move target (0x2ad, 0x8a), done 0
    m.state = 4;                                                               // BN 0x1d3988 navisys = 4
}

// freeNavi (BN 0x1d39b4): cancel everything and go to state 0.
inline void naviFree(NaviHud& m) {
    naviCancelAll(m);                                                          // BN 0x1d39b4 cancel attach, move, slots
    m.state = 0;                                                               // BN 0x1d39b4 navisys = 0
}

// The dash phase (BN 0x1d39ec, the states 2 and 3): f = *DistNext, nudged by the key word (bit 2 -1.0 m, bit 3
// +1.0 m, BN 0x1d39ec key bits 2/3); P = (int)(f*100.0f) (truncated, Ghidra 0x1d3b30); the slot 3
// value (+0x2c) is the position of P in the 18-step dash of period W.
inline void naviDashPhase(NaviHud& m, uint32_t keyBits) {
    float f = *m.distPtr;                                                      // BN 0x1d39ec *(*distPtr)
    if (keyBits & 4u) f -= 1.0f;                                               // BN 0x1d39ec key bit 2 -> f - 1.0 (0x3f800000)
    if (keyBits & 8u) f += 1.0f;                                               // BN 0x1d39ec key bit 3 -> f + 1.0 (0x3f800000)
    const int p = static_cast<int>(f * 100.0f);                                // BN 0x1d39ec f * 100.0 (0x42c80000); truncated (Ghidra 0x1d3b30)
    const int w = m.W;
    int v;
    if (p < 0) v = 0x12 - ((0 - p) % w) * 0x12 / w;                            // BN 0x1d39ec 0x12 - idiv(idivmod(0 - P, W) * 0x12, W)
    else v = (p % w) * 0x12 / w;                                               // BN 0x1d39ec idiv(idivmod(P, W) * 0x12, W)
    if (void* rec = m.slot[3]) WI(rec, 0x2c, v);                               // BN 0x1d39ec slot3 v (+0x2c) = the dash position
}

// The navi base knob (default ON, DGF_NAVI_POSBASE=0 opts out): measures the walk distance on the chain of
// the train's route position (the base distNext already uses) instead of the station-based runStartChain.
inline bool naviPosBaseKnob() {
    static const bool on = [] {
        const char* v = std::getenv("DGF_NAVI_POSBASE");
        return !(v != nullptr && v[0] == '0');   // default on; DGF_NAVI_POSBASE=0 opts out
    }();
    return on;
}

// The walk distance of an entry (BN 0x1d4a88-0x1d4a9e): RunDir > 0: pos - RunPos; else RunPos - pos. With the knob-on
// base the entry's chain meter is pos + runStartChain and the train's is trainChain, so the distance is the chain
// difference signed by the run direction (trainChain < 0 keeps the original form). The reversed event frame
// (point-to-point stage direction 0: t.pos = runStartChain - m, the distance ahead of the run start) measures the
// distance on that axis: d = pos - runPos — the same ascending-distance-ahead order the original's walk meets its
// list in (the original's RunPos descends on a reverse run; the port's runPos counts travelled metres).
inline float naviWalkDist(const GameState& s, const EventTagEntry& tag, bool posBase, float trainChain) {
    if (posBase && trainChain >= 0.0f) {
        const float eventChain = tag.pos + s.evt.runStartChain;
        return (s.train.runDir > 0.0f) ? (eventChain - trainChain) : (trainChain - eventChain);
    }
    if (s.evt.posReversed) return tag.pos - s.runPos;
    return (s.train.runDir > 0.0f) ? (tag.pos - s.runPos) : (s.runPos - tag.pos);
}

// _put_eventtrigger (BN 0x1d49bc): the navi strip content of one frame. The next-station marker (BN 0x1d4a0c),
// then the walk over evt.groups[0] in the run direction (BN 0x1d4a32-0x1d4ae4) with the dispatch by type, and the
// counter epilogue (BN 0x1d4ae6). The teitsu rows of the next station are included (the option +0x14 == 1 gate).
inline void naviEventTrigger(NaviHud& m, int anim) {
    auto* s = nativeGameSession();
    if (!s || !m.distPtr || !m.attach) return;
    SprGroup* g = grp(m.attach);
    if (!g) return;
    const int ax = g->base_x;                                                  // BN 0x1d49bc **(move+0x14): the anchor x
    const int ay = g->base_y;                                                  // BN 0x1d49bc **(move+0x18): the anchor y
    const uint32_t a = static_cast<uint32_t>(r128(anim * m.fade));            // BN 0x1d49bc a = (gameSpAnim * fade) / 128
    const float dn = *m.distPtr;                                               // BN 0x1d49f0 vldr s0, [distPtr]
    // The train's chain meter, for the knob-on walk base (one chainMetersAt per frame; -1 when unavailable).
    const bool posBase = naviPosBaseKnob();
    float trainChain = -1.0f;
    if (posBase && s->route.binding && s->route.binding->lineMap)
        trainChain = evtsys::chainMetersAt(const_cast<MapData&>(*s->route.binding->lineMap),
                                           s->route.position.routeId, s->route.position.dist);
    dgf::_spnavi_inittag();                                                    // BN 0x1d49dc _spnavi_inittag (index walk)
    // The next-station marker (BN 0x1d4a0c-0x1d4b48): dn in [-75, R+75); style 0 when dn == DistStop.
    if (dn >= -75.0f && dn < static_cast<float>(m.R + 75)) {                   // BN 0x1d49f8 (-75.0 = 0xc2960000); 0x1d4a10 R+75 (0x4b)
        naviPutLineObj(dn == s->train.distStop ? 0 : 1, m.R, ax, ay, dn, a);   // BN 0x1d4b2a-0x1d4b48 (style 0 when dn == _DistStop)
    }
    // The teitsu rows of the next station (BN 0x1d4a26 / 0x1d4b58, the option gate getOptionData()+0x14 == 1).
    // A row matches when its station key is the next station's (BN 0x1d4b5e getStNameNo(cur+1); the port keys by
    // activeStationKey, the same next-station meaning). rel = dn - row.pos (BN 0x1d4bb2-0x1d4bbe). Type 2 is a belt
    // in [-325, R+75) (BN 0x1d4c0c); types 0 and 1 are lineobj styles 2 and 3 in [-75, R+75) (BN 0x1d4bc4, 0x1d4bee).
    if (s->optTeitsuTeisoku == 1) {                                            // BN 0x1d4a26-0x1d4a2e opt+0x14 == 1
        const int dia = s->diagramIndex;
        const bool diaOk = dia >= 0 && dia < kTeitsuDiagramSlots;
        const int start = diaOk ? kTeitsuChainStart[dia] : 0;
        const int count = diaOk ? kTeitsuChainCount[dia] : 0;
        if (start >= 0 && count > 0) {                                         // BN 0x1d4b58 table present (not null)
            for (int i = start; i < start + count; ++i) {
                const TeitsuRecord& r = kTeitsuRecords[i];
                if (r.stationKey != s->activeStationKey) continue;             // BN 0x1d4b5e-0x1d4b62 the next station key
                const float rel = dn - r.distM;                                // BN 0x1d4bb2-0x1d4bbe dn - row.pos
                if (r.ttFlg == 2) {
                    if (rel >= -325.0f && rel < static_cast<float>(m.R + 75))  // BN 0x1d4c0c (-325.0 = 0xc3a28000); R+75 (0x4b)
                        naviPutBelt(m.n, m.R, ax, ay, rel, a);                 // BN 0x1d4c0c belt
                } else if (r.ttFlg == 0 || r.ttFlg == 1) {
                    if (rel >= -75.0f && rel < static_cast<float>(m.R + 75))   // BN 0x1d4bc4 (-75.0); R+75 (0x4b)
                        naviPutLineObj(2 + r.ttFlg, m.R, ax, ay, rel, a);      // BN 0x1d4bee (style 3), BN 0x1d4e52 (style 2)
                }
            }
        }
    }

    // The walk (BN 0x1d4a32-0x1d4ae4): the next group-0 entry in the run direction until the bound.
    const int counter = physatc_detail::naviFrameCounter;                       // the counter the placers read (BN 0x1d3fb4 counter/60)
    for (int idx = dgf::_spnavi_getnexttag(); idx >= 0 && evtsys::checkEventListUse(0, idx);
         idx = dgf::_spnavi_getnexttag()) {
        EventTagEntry& tag = s->evt.groups[0][idx];                            // BN 0x1d4a7e the walk entry t
        const float d = naviWalkDist(*s, tag, posBase, trainChain);            // BN 0x1d4a88-0x1d4a9e RunDir > 0: pos - RunPos (else RunPos - pos)
        if (d < -75.0f) continue;                                              // BN 0x1d4aa2-0x1d4aa6 (-75.0): skip
        if (d >= static_cast<float>(m.R + 75)) break;                          // BN 0x1d4aac-0x1d4ac0 (R+75): stop the walk
        const int type = tag.type;                                             // BN 0x1d4ac2 (the s16 at +0x08)
        if (static_cast<unsigned>(type - 0x35) <= 0x18u) {                     // BN 0x1d4ac6-0x1d4ad0 type-0x35 <= 0x18 -> _put_limit
            naviPutLimit(m.R, ax, ay, type, d, a, counter);
        } else if (static_cast<unsigned>(type - 0x4f) <= 6u) {                 // BN 0x1d4a52-0x1d4a56 type-0x4f <= 6 -> _put_atclimit
            // BN 0x1d4b12 _put_atclimit (its getAtcLimit read, (int)): getAtcLimit 0x1ba8e4 clamps the sign index to the event's atcSigBuf value (the rank behind a front train, 7 = free).
            // The index-world buffer (evtsys::atcBuf, filled at every leg start and ranked by controlAtc's front train scan) stands in for the raw atcSigBuf the memory mirror never holds.
            int v;
            if (evtsys::atcBufActive()) {
                int ai = evtsys::atcBufRank(idx, tag.type - 0x4e);
                if (ai < 0) ai = 0;
                if (ai > 9) ai = 9;
                v = static_cast<int>(kAtcSpeedTable[ai]);
            } else {
                v = static_cast<int>(impl_getAtcLimit_sel(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&tag)), tag.type));
            }
            naviPutAtcLimit(m.R, ax, ay, v, d, a, counter);
        } else if (type >= 0x24 && type <= 0x2c) {                             // BN 0x1d4a5c-0x1d4a66 0x24..0x2c -> _put_signal
            {
                static const bool sigTrace = std::getenv("DGF_ATS_REC_TRACE") != nullptr;   // diagnostic, default off (hl3 2026-11-14): the strip's signal and the aspect it reads
                if (sigTrace) std::fprintf(stderr, "[navisig] idx=%d d=%.2f type=%d aspect=%d bucket=%d alpha=%u\n", idx, static_cast<double>(d), tag.type, naviSignalAspect(idx), naviSignalBucket(naviSignalAspect(idx)), static_cast<unsigned>(a));
            }
            naviPutSignal(m.R, ax, ay, d, a, naviSignalBucket(naviSignalAspect(idx)));   // _put_signal 0x1d45b4: getTriggerSignal + choiceSinal (DGF_NAVI_SIGNAL=0: group 0 always)
        } else if (type == 0x4e) {                                             // BN 0x1d4a68-0x1d4a6c 0x4e -> _put_limitend
            naviPutLimitEnd(m.R, ax, ay, d, a, counter);
        }
    }
    naviCounterTick(s->gameCondition);                                         // BN 0x1d4ae6-0x1d4b06 the counter epilogue
}

// procNavi (BN 0x1d39ec): the state machine, the dash and the trail for states 2 and 3, and the chrome alpha
// loop, which runs in every state with this frame's fade. keyBits is the debug key word (inkeyP+0x2c); 0 unless the
// debug keys are held.
inline void naviProc(NaviHud& m, uint32_t keyBits = 0) {
    auto* s = nativeGameSession();
    if (!s) return;
    const int anim = s->gameSpAnim;                                            // BN 0x1d39ec data_6d4ba0 (gameSpAnim)
    switch (m.state) {
    case 1:                                                                    // BN case 0: hidden
        if (moveDone(m.move)) m.state = 4;                                     // BN case 0 *(move+0x34) == 1 -> navisys = 4
        [[fallthrough]];
    case 4: {                                                                  // BN case 3 (label 0x1d3a24): sliding out
        const int nf = m.fade - 8;                                             // BN label_1d3a24 subs #8
        m.fade = nf < 0 ? 0 : nf;                                              // BN label_1d3a24 it mi; movs #0
        break;
    }
    case 2:                                                                    // BN case 1: sliding in
        if (moveDone(m.move)) m.state = 3;                                     // BN case 1 *(move+0x34) == 1 -> navisys = 3
        [[fallthrough]];
    case 3: {                                                                  // BN case 2: shown
        naviDashPhase(m, keyBits);
        naviEventTrigger(m, anim);                                             // BN case 1/2 _put_eventtrigger(&navisys), before the fade step
        const int nf = m.fade + 8;                                             // BN case 1/2 r1 = fade + 8
        m.fade = nf > 0x80 ? 0x80 : nf;                                        // BN case 1/2 clamp to 0x80
        break;
    }
    default:                                                                   // BN r3 > 3: state 0 or > 4, no change
        break;
    }
    // The chrome alpha (BN 0x1d39ec tail): b = (gameSpAnim * fade) / 128; slot i colour words get the top byte
    // a = (alphatbl[i] * b) / 128 (the rgb is kept). Free slots are null and skipped.
    const int b = r128(anim * m.fade);                                         // BN 0x1d39ec r11_1 = (gameSpAnim * fade) / 128
    for (int i = 0; i < m.count && i < 7; ++i) {
        void* rec = m.slot[i];
        if (!rec) continue;
        const int ai = r128(kNaviAlphaTbl[i] * b);                             // BN 0x429bb8 alphatbl[i] * (b) / 128
        setAlphaWords(rec, static_cast<uint32_t>(ai) << 24);                   // BN 0x1d39ec colour words +0x30/+0x38/+0x40/+0x48
    }
}

}  // namespace hudsp
}  // namespace dgf
